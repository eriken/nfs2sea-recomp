"""Reset synthetic sessions without touching game assets or other race modes."""
import contextlib
import fcntl
import importlib.util
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'launcher'))
spec = importlib.util.spec_from_file_location('reset_backend', Path(__file__).resolve().parents[1] / 'launcher/backend.py')
backend = importlib.util.module_from_spec(spec)
spec.loader.exec_module(backend)
SETTINGS = 0x10c
END = SETTINGS + 1 + 8 + 0x2c8


def record(mode):
    payload = bytearray((i * 13) & 255 for i in range(END + 1 + 0x12 + 9))
    payload[5:7] = bytes((0, mode))
    payload[12] = 4
    payload[SETTINGS] = int(mode == 1)
    payload[END] = int(mode == 2)
    value = 2166136261
    for byte in payload:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return b'NFS2SES\x01' + value.to_bytes(4, 'little') + payload


class TournamentResetTests(unittest.TestCase):
    def test_clears_both_tournament_copies_and_preserves_preferences(self):
        with tempfile.TemporaryDirectory() as temporary:
            data = Path(temporary)
            original = record(1)
            for name in ('session-state.dat', 'session-tournament.dat'):
                (data / name).write_bytes(original)
            untouched = {'session-single-race.dat': record(0), 'session-knockout.dat': record(2),
                         'config.dat': b'native settings', 'player.tou': b'manual tournament save'}
            for name, content in untouched.items():
                (data / name).write_bytes(content)
            self.assertTrue(backend.reset_tournament_progress(data))
            for name in ('session-state.dat', 'session-tournament.dat'):
                changed = (data / name).read_bytes()
                self.assertEqual(changed[:8], original[:8])
                expected = bytearray(original[12:])
                expected[12] = 0
                expected[16:20] = bytes(4)
                expected[SETTINGS:END] = bytes(END - SETTINGS)
                self.assertEqual(changed[12:], expected)
                # A fresh valid record uses the same bounded size and checksum.
                value = 2166136261
                for byte in changed[12:]:
                    value = ((value ^ byte) * 16777619) & 0xffffffff
                self.assertEqual(changed[8:12], value.to_bytes(4, 'little'))
            for name, content in untouched.items():
                self.assertEqual((data / name).read_bytes(), content)
            self.assertFalse(any(p.name.startswith('.reset-') for p in data.iterdir()))

    def test_other_active_modes_remain_byte_identical(self):
        for mode in (0, 2):
            with self.subTest(mode=mode), tempfile.TemporaryDirectory() as temporary:
                data = Path(temporary)
                (data / 'session-tournament.dat').write_bytes(record(1))
                active = record(mode)
                (data / 'session-state.dat').write_bytes(active)
                backend.reset_tournament_progress(data)
                self.assertEqual((data / 'session-state.dat').read_bytes(), active)
                self.assertEqual((data / 'session-tournament.dat').read_bytes()[12 + SETTINGS], 0)

    def test_legacy_active_tournament_without_bank_is_reset(self):
        with tempfile.TemporaryDirectory() as temporary:
            data = Path(temporary)
            self.assertFalse(backend.reset_tournament_progress(data))
            (data / 'session-state.dat').write_bytes(record(1))
            self.assertTrue(backend.reset_tournament_progress(data))
            self.assertEqual((data / 'session-state.dat').read_bytes()[12 + SETTINGS], 0)

    def test_invalid_record_cannot_partially_reset_other_copy(self):
        bad = bytearray(record(1)); bad[-1] ^= 1
        for invalid in (b'partial', bytes(bad), record(1) + b'extra'):
            with self.subTest(invalid=invalid[:8]), tempfile.TemporaryDirectory() as temporary:
                data = Path(temporary)
                valid = record(1)
                (data / 'session-tournament.dat').write_bytes(valid)
                (data / 'session-state.dat').write_bytes(invalid)
                with self.assertRaises(RuntimeError):
                    backend.reset_tournament_progress(data)
                self.assertEqual((data / 'session-tournament.dat').read_bytes(), valid)
                self.assertEqual((data / 'session-state.dat').read_bytes(), invalid)

    def test_selected_disc_reset_uses_existing_shared_data_only(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary); image = root / 'disc.iso'; image.write_bytes(b'synthetic disc')
            data = root / 'Installations' / backend.digest(image) / 'GameData'
            data.mkdir(parents=True)
            (data / 'session-tournament.dat').write_bytes(record(1))
            other = root / 'Installations/other-disc/GameData'
            other.mkdir(parents=True); (other / 'session-tournament.dat').write_bytes(record(1))
            with mock.patch.object(backend, 'open_disc_image', return_value=contextlib.nullcontext(image)):
                self.assertTrue(backend.reset_selected_tournament(image, root))
            self.assertEqual((data / 'session-tournament.dat').read_bytes()[12 + SETTINGS], 0)
            self.assertEqual((other / 'session-tournament.dat').read_bytes(), record(1))

    def test_reset_action_never_builds_or_launches_and_respects_lock(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            argv = ['backend.py', '--image', str(root / 'disc.iso'), '--resources', str(root / 'resources'),
                    '--cache-root', str(root), '--reset-tournament']
            with mock.patch.object(sys, 'argv', argv), contextlib.redirect_stdout(io.StringIO()), \
                    mock.patch.object(backend, 'reset_selected_tournament', return_value=True) as reset, \
                    mock.patch.object(backend, 'prepare') as prepare, \
                    mock.patch.object(backend.subprocess, 'run') as launch:
                with (root / 'launcher.lock').open('a') as lock:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    self.assertEqual(backend.main(), 1)
                    reset.assert_not_called()
                self.assertEqual(backend.main(), 0)
                reset.assert_called_once()
                prepare.assert_not_called()
                launch.assert_not_called()

"""Removing imported game files must keep saves and allow a clean re-import."""
import contextlib
import fcntl
import importlib.util
import io
import json
import os
from pathlib import Path
import plistlib
import sys
import tempfile
import unittest
from unittest import mock

from tools.prepare_game_data import prepare as prepare_disc

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'launcher'))

spec = importlib.util.spec_from_file_location('backend', Path(__file__).resolve().parents[1] / 'launcher/backend.py')
backend = importlib.util.module_from_spec(spec)
spec.loader.exec_module(backend)


def make_assets(root):
    assets = root / 'Games' / 'NFS2SEA'
    data = assets / 'disc-hash' / 'GameData'
    (data / 'GAMEDATA/TRACKS').mkdir(parents=True)
    (data / 'GAMEDATA/TRACKS/track.dat').write_text('disc track')
    (data / 'install.win').write_text('fixture')
    return assets


class RemoveGameFilesTests(unittest.TestCase):
    def test_removes_assets_and_empty_games_folder_only(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            assets = make_assets(root)
            saves = root / 'Application Support/NFS2SEA/Installations/disc-hash/GameData'
            saves.mkdir(parents=True)
            (saves / 'session-state.dat').write_text('saved progress')
            self.assertTrue(backend.remove_game_files(assets))
            self.assertFalse(assets.exists())
            self.assertFalse((root / 'Games').exists())
            self.assertEqual((saves / 'session-state.dat').read_text(), 'saved progress')

    def test_keeps_other_games_and_reports_nothing_to_remove(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            assets = make_assets(root)
            other = root / 'Games' / 'Other Game'
            other.mkdir()
            self.assertTrue(backend.remove_game_files(assets))
            self.assertTrue(other.is_dir())
            self.assertFalse(backend.remove_game_files(assets))
            self.assertFalse(backend.remove_game_files(root / 'Missing' / 'NFS2SEA'))

    def test_refuses_linked_folder_and_leaves_target_intact(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            target = make_assets(root / 'External')
            games = root / 'Games'
            games.mkdir()
            (games / 'NFS2SEA').symlink_to(target, target_is_directory=True)
            with self.assertRaises(RuntimeError):
                backend.remove_game_files(games / 'NFS2SEA')
            self.assertTrue((target / 'disc-hash/GameData/install.win').is_file())

    def test_finishes_an_interrupted_removal(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            leftover = make_assets(root)
            leftover = leftover.rename(leftover.parent / '.NFS2SEA-removing-123')
            assets = root / 'Games' / 'NFS2SEA'
            self.assertTrue(backend.remove_game_files(assets))
            self.assertFalse(leftover.exists())
            self.assertFalse((root / 'Games').exists())

    def test_reimport_after_removal_restores_assets_and_keeps_saves(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            iso = root / 'disc.iso'
            iso.write_bytes(b'disc fixture')
            disc = root / 'disc'
            (disc / 'GAMEDATA/TRACKS').mkdir(parents=True)
            (disc / 'GAMEDATA/TRACKS/track.dat').write_text('disc track')
            (disc / 'FEDATA/PC/CONFIG').mkdir(parents=True)
            (disc / 'FEDATA/PC/CONFIG/config.dat').write_text('default settings')
            for name in ('INSTALL.NFS', 'NFS2SEA.EXE', 'EACSND.DLL'):
                (disc / name).write_text(name)
            (root / 'release.json').write_text(json.dumps({
                'build_id': 'cached',
                'executable_sha256': backend.digest(disc / 'NFS2SEA.EXE'),
                'sound_sha256': backend.digest(disc / 'EACSND.DLL'),
            }))
            cache_root = root / 'Application Support'
            assets_root = root / 'Games' / 'NFS2SEA'
            mounted = plistlib.dumps({'system-entities': [{'mount-point': str(disc)}]})
            with mock.patch.object(backend, 'cache_valid', return_value=True), \
                    mock.patch.object(backend.subprocess, 'check_output', return_value=mounted), \
                    mock.patch.object(backend, 'run', side_effect=lambda cmd, log, env: prepare_disc(disc, cmd[-1])):
                _, data = backend.prepare_iso(iso, root, cache_root, io.StringIO(), assets_root=assets_root)
                save = data / 'session-state.dat'
                save.write_text('saved progress')
                self.assertTrue(backend.remove_game_files(assets_root))
                self.assertFalse((data / 'GAMEDATA/TRACKS/track.dat').exists())
                backend.prepare_iso(iso, root, cache_root, io.StringIO(), assets_root=assets_root)
            self.assertEqual((data / 'GAMEDATA/TRACKS/track.dat').read_text(), 'disc track')
            self.assertEqual((data / 'FEDATA/PC/CONFIG/config.dat').read_text(), 'default settings')
            self.assertEqual(save.read_text(), 'saved progress')

    def test_remove_action_needs_no_disc_never_launches_and_respects_lock(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            assets = make_assets(root)
            argv = ['backend.py', '--resources', str(root / 'resources'), '--cache-root', str(root),
                    '--remove-game-files']
            output = io.StringIO()
            with mock.patch.object(sys, 'argv', argv), contextlib.redirect_stdout(output), \
                    mock.patch.object(backend, 'default_assets_root', return_value=assets), \
                    mock.patch.object(backend, 'prepare') as prepare, \
                    mock.patch.object(backend.subprocess, 'run') as launch:
                with (root / 'launcher.lock').open('a') as lock:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    self.assertEqual(backend.main(), 1)
                    self.assertTrue(assets.is_dir())
                self.assertEqual(backend.main(), 0)
                prepare.assert_not_called()
                launch.assert_not_called()
            self.assertFalse(assets.exists())
            self.assertIn('STATUS: Game files removed.', output.getvalue())

    def test_launch_still_requires_a_disc_image(self):
        with tempfile.TemporaryDirectory() as temporary:
            argv = ['backend.py', '--resources', temporary, '--cache-root', temporary]
            with mock.patch.object(sys, 'argv', argv), contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit):
                    backend.main()


if __name__ == '__main__':
    unittest.main()

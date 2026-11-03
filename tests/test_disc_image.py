"""Disc import fixtures contain invented sectors, never game files."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('disc_image', Path(__file__).resolve().parents[1] / 'launcher/disc_image.py')
disc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(disc)


def filesystem():
    sectors = [bytes([index % 251]) * 2048 for index in range(301)]
    sectors[16] = b'\x01CD001\x01' + bytes(2048 - 7)
    return b''.join(sectors)


def raw(data, mode):
    size, offset = disc.MODES[mode]
    result = bytearray()
    for i in range(0, len(data), 2048):
        sector = bytearray(size)
        if size == 2352:
            sector[:12] = disc.SYNC
            sector[15] = 1 if mode.startswith('MODE1') else 2
        sector[offset:offset + 2048] = data[i:i + 2048]
        result.extend(sector)
    return bytes(result)


class DiscImageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.data = filesystem()

    def cue(self, mode='MODE1/2352', prefix=0, tail=''):
        binary = self.root / 'Disc Track.bin'
        binary.write_bytes(bytes(prefix * disc.MODES[mode][0]) + raw(self.data, mode))
        cue = self.root / 'disc.cue'
        cue.write_text(f'REM Invented test data\nFILE "Disc Track.bin" BINARY\n TRACK 01 {mode}\n INDEX 01 00:00:{prefix:02d}\n' + tail)
        return cue, binary

    def test_all_sector_modes_extract_exact_payload_across_blocks(self):
        for mode in disc.MODES:
            with self.subTest(mode=mode):
                cue, _ = self.cue(mode, prefix=2)
                output = self.root / 'output.iso'
                disc.convert_cue(cue, output)
                self.assertEqual(output.read_bytes(), self.data)
                output.unlink()

    def test_shared_bin_stops_before_audio_pregap(self):
        cue, binary = self.cue(tail=' TRACK 02 AUDIO\n INDEX 00 00:04:01\n INDEX 01 00:04:03\n')
        with binary.open('ab') as stream:
            stream.write(b'audio!' * 392 * 4)
        disc.convert_cue(cue, self.root / 'data.iso')
        self.assertEqual((self.root / 'data.iso').read_bytes(), self.data)

    def test_separate_audio_file_and_filename_case(self):
        cue, binary = self.cue(tail='FILE "Audio.bin" BINARY\n TRACK 02 AUDIO\n INDEX 01 00:00:00\n')
        binary.rename(binary.with_name('DISC TRACK.BIN'))
        disc.convert_cue(cue, self.root / 'data.iso')
        self.assertEqual((self.root / 'data.iso').read_bytes(), self.data)

    def test_temporary_image_cleanup_on_failure_and_success(self):
        cue, _ = self.cue()
        for fail in (False, True):
            try:
                with disc.open_disc_image(cue, self.root, lambda _: None) as image:
                    self.assertEqual(image.read_bytes(), self.data)
                    if fail:
                        raise RuntimeError('Preparation failed')
            except RuntimeError:
                self.assertTrue(fail)
            self.assertFalse(image.exists())
            self.assertFalse(list(self.root.glob('disc-import-*')))
        with disc.open_disc_image(self.root / 'existing.iso', self.root, lambda _: None) as image:
            self.assertEqual(image, self.root / 'existing.iso')

    def test_bin_selection_requires_matching_cue(self):
        cue, binary = self.cue()
        with self.assertRaisesRegex(ValueError, 'Select the .cue'):
            with disc.open_disc_image(binary, self.root, lambda _: None):
                self.fail('Must not guess tracks')
        cue.rename(binary.with_suffix('.cue'))
        with disc.open_disc_image(binary, self.root, lambda _: None) as image:
            self.assertEqual(image.read_bytes(), self.data)

    def test_rejects_missing_truncated_and_wrong_format_data(self):
        cue, binary = self.cue()
        binary.unlink()
        with self.assertRaisesRegex(ValueError, 'Missing CUE'):
            disc.data_track(cue)
        for data, error in [(raw(self.data, 'MODE1/2352')[:-1], 'truncated'),
                            (bytes(2352 * 301), 'sector format')]:
            binary.write_bytes(data)
            with self.assertRaisesRegex(ValueError, error):
                disc.convert_cue(cue, self.root / error)

    def test_rejects_mode2_form2_and_non_filesystem(self):
        cue, binary = self.cue('MODE2/2352')
        data = bytearray(binary.read_bytes());data[18] = data[22] = 0x20;binary.write_bytes(data)
        with self.assertRaisesRegex(ValueError, 'Form 2'):
            disc.convert_cue(cue, self.root / 'form2.iso')
        cue, binary = self.cue('MODE1/2048')
        binary.write_bytes(bytes(301 * 2048))
        with self.assertRaisesRegex(ValueError, 'ISO 9660'):
            disc.convert_cue(cue, self.root / 'invalid.iso')

    def test_rejects_bad_track_layout_and_unsafe_paths(self):
        for text in [
            'FILE "../disc.bin" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00',
            'FILE "C:\\disc.bin" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00',
            'FILE "disc.bin" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:60:00',
            'FILE "disc.bin" BINARY\nTRACK 01 MODE1/2352',
            'FILE "disc.bin" BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00',
            'FILE "disc.bin" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\nTRACK 02 MODE1/2352\nINDEX 01 01:00:00',
        ]:
            with self.subTest(text=text):
                cue=self.root/'bad.cue';cue.write_text(text)
                with self.assertRaises(ValueError):
                    disc.data_track(cue)

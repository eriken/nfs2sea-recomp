import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
def load(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tools' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module

policy = load('check_source_only')
prepare = load('prepare_game_data')

class SourceWorkflowTests(unittest.TestCase):
    def test_asset_and_disguised_binary_are_rejected(self):
        self.assertIsNotNone(policy.violation('track.qfs', b'example'))
        self.assertIsNotNone(policy.violation('include/fake.h', b'MZexample'))
        self.assertIsNotNone(policy.violation('generated/code.cpp', b'// generated'))
        self.assertIsNotNone(policy.violation('src/segment.cpp', b'const int Application::s_AUTOSegment[] = {};'))
        self.assertIsNone(policy.violation('src/runtime.cpp', b'// runtime code'))

    def test_readme_screenshots_are_the_only_allowed_images(self):
        webp = b'RIFF\x10\x00\x00\x00WEBPVP8 ' + b'\x00' * 8
        png = b'\x89PNG\r\n\x1a\n' + b'\x00' * 8
        self.assertIsNone(policy.violation('docs/images/race.webp', webp))
        self.assertIsNone(policy.violation('docs/images/launcher.png', png))
        # Wrong place, nested, disguised, or oversized images are still rejected.
        self.assertIsNotNone(policy.violation('assets/race.webp', webp))
        self.assertIsNotNone(policy.violation('docs/images/extra/race.webp', webp))
        self.assertIsNotNone(policy.violation('docs/images/track.webp', b'MZexample'))
        self.assertIsNotNone(policy.violation('docs/images/track.qfs', webp))
        big = webp + b'\x00' * policy.SCREENSHOT_MAX_BYTES
        self.assertIsNotNone(policy.violation('docs/images/race.webp', big))

    def test_prepare_preserves_existing_saves(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cd = root / 'disc'
            cd.mkdir()
            for directory in ('fedata', 'gamedata'):
                (cd / directory).mkdir()
            for name in ('nfs2sea.exe', 'eacsnd.dll', 'install.nfs'):
                (cd / name).write_text('synthetic test fixture')
            output = prepare.prepare(cd, root / 'output')
            self.assertTrue((output / 'install.win').exists())
            save = output / 'save.dat'
            save.write_text('keep this save')
            with self.assertRaises(ValueError):
                prepare.prepare(cd, output)
            self.assertEqual(save.read_text(), 'keep this save')
            self.assertFalse((output / 'NFS2SEN.EXE').exists())

if __name__ == '__main__':
    unittest.main()

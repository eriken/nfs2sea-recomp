"""Check private-cache invalidation without proprietary game files."""
import importlib.util
import sys
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock
import io
import plistlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'launcher'))

spec = importlib.util.spec_from_file_location('backend', Path(__file__).resolve().parents[1] / 'launcher/backend.py')
backend = importlib.util.module_from_spec(spec)
spec.loader.exec_module(backend)

class LauncherCacheTests(unittest.TestCase):
    def test_modified_binary_or_new_build_requires_preparation(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / 'bin').mkdir()
            (root / 'GameData').mkdir()
            binary = root / 'bin/nfs2sea'
            binary.write_bytes(b'test fixture')
            (root / 'GameData/install.win').write_text('fixture')
            (root / 'installation.json').write_text(json.dumps({'iso_sha256': 'disc', 'build_id': 'build', 'binary_sha256': backend.digest(binary)}))
            self.assertTrue(backend.cache_valid(root, 'disc', 'build'))
            self.assertFalse(backend.cache_valid(root, 'other-disc', 'build'))
            self.assertFalse(backend.cache_valid(root, 'disc', 'new-build'))
            binary.write_bytes(b'changed')
            self.assertFalse(backend.cache_valid(root, 'disc', 'build'))

    def test_interrupted_preparation_is_not_reused(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.assertFalse(backend.cache_valid(root, 'disc', 'build'))
            (root / 'installation.json').write_text('{incomplete')
            self.assertFalse(backend.cache_valid(root, 'disc', 'build'))


class GameBundleTests(unittest.TestCase):
    def test_bundle_uses_private_binary_and_refreshes_when_it_changes(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary)
            directory=root/'private';resources=root/'resources'
            for parent in (directory/'bin',directory/'Frameworks',resources): parent.mkdir(parents=True)
            binary=directory/'bin/nfs2sea';binary.write_bytes(b'private compiled fixture')
            (directory/'Frameworks/libSDL3.0.dylib').write_bytes(b'SDL fixture')
            (resources/'Launcher.icns').write_bytes(b'generated fallback fixture')
            with mock.patch.object(backend,'run') as sign:
                executable=backend.game_bundle(directory,resources,io.StringIO())
                self.assertEqual(executable.read_bytes(),binary.read_bytes())
                self.assertEqual(sign.call_count,1)
                info=plistlib.loads((executable.parents[1]/'Info.plist').read_bytes())
                self.assertEqual(info['CFBundleIdentifier'],'io.github.eriken.nfs2sea-game')
                self.assertTrue(executable.is_relative_to(directory))
                backend.game_bundle(directory,resources,io.StringIO())
                self.assertEqual(sign.call_count,1)
                binary.write_bytes(b'updated compiled fixture')
                backend.game_bundle(directory,resources,io.StringIO())
                self.assertEqual(sign.call_count,2)
                self.assertEqual(executable.read_bytes(),binary.read_bytes())

    def test_signed_output_bytes_are_cached_and_tampering_rebuilds(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary);directory=root/'private';resources=root/'resources'
            for parent in (directory/'bin',directory/'Frameworks',resources): parent.mkdir(parents=True)
            (directory/'bin/nfs2sea').write_bytes(b'unsigned fixture')
            (directory/'Frameworks/libSDL3.0.dylib').write_bytes(b'SDL fixture')
            (resources/'Launcher.icns').write_bytes(b'fallback fixture')
            def sign_copy(command, log):
                executable=Path(command[-1])/'Contents/MacOS/nfs2sea'
                executable.write_bytes(executable.read_bytes()+b' signed')
            with mock.patch.object(backend,'run',side_effect=sign_copy) as sign:
                executable=backend.game_bundle(directory,resources,io.StringIO())
                backend.game_bundle(directory,resources,io.StringIO())
                self.assertEqual(sign.call_count,1)
                executable.write_bytes(b'corrupted copy')
                backend.game_bundle(directory,resources,io.StringIO())
                self.assertEqual(sign.call_count,2)
                self.assertEqual(executable.read_bytes(),b'unsigned fixture signed')

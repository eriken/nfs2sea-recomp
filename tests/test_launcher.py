"""Check private-cache invalidation without proprietary game files."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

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

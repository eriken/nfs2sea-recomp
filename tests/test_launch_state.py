"""The launcher's Build/Launch label must match what Launch will actually do."""
import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'launcher'))

spec = importlib.util.spec_from_file_location('backend', Path(__file__).resolve().parents[1] / 'launcher/backend.py')
backend = importlib.util.module_from_spec(spec)
spec.loader.exec_module(backend)

BUILD_ID = 'build-0123456789abcdef'


def fixture(root):
    """Return (image, resources, cache_root, assets_root) for a fully prepared game."""
    image = root / 'disc.iso'
    image.write_bytes(b'disc fixture')
    iso_hash = backend.digest(image)
    resources = root / 'resources'
    resources.mkdir()
    (resources / 'release.json').write_text(json.dumps({'build_id': BUILD_ID}))
    cache_root = root / 'Application Support'
    directory = cache_root / 'Installations' / (iso_hash + '-' + BUILD_ID[:12])
    (directory / 'bin').mkdir(parents=True)
    binary = directory / 'bin/nfs2sea'
    binary.write_bytes(b'game binary')
    (directory / 'installation.json').write_text(json.dumps(
        {'iso_sha256': iso_hash, 'build_id': BUILD_ID, 'binary_sha256': backend.digest(binary)}))
    assets_root = root / 'Games' / 'NFS2SEA'
    (assets_root / iso_hash / 'GameData').mkdir(parents=True)
    (assets_root / iso_hash / 'GameData/install.win').write_text('fixture')
    return image, resources, cache_root, assets_root


class LaunchStateTests(unittest.TestCase):
    def test_prepared_game_is_ready(self):
        with tempfile.TemporaryDirectory() as temporary:
            image, resources, cache_root, assets_root = fixture(Path(temporary))
            self.assertEqual(backend.launch_state(image, resources, cache_root, assets_root), 'ready')

    def test_new_launcher_build_needs_building(self):
        with tempfile.TemporaryDirectory() as temporary:
            image, resources, cache_root, assets_root = fixture(Path(temporary))
            (resources / 'release.json').write_text(json.dumps({'build_id': 'newer-build-id'}))
            self.assertEqual(backend.launch_state(image, resources, cache_root, assets_root), 'build')

    def test_removed_game_files_need_importing(self):
        with tempfile.TemporaryDirectory() as temporary:
            image, resources, cache_root, assets_root = fixture(Path(temporary))
            backend.remove_game_files(assets_root)
            self.assertEqual(backend.launch_state(image, resources, cache_root, assets_root), 'build')

    def test_other_or_missing_disc_needs_building(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            image, resources, cache_root, assets_root = fixture(root)
            other = root / 'other.iso'
            other.write_bytes(b'another disc')
            self.assertEqual(backend.launch_state(other, resources, cache_root, assets_root), 'build')
            self.assertEqual(backend.launch_state(root / 'missing.iso', resources, cache_root, assets_root), 'build')

    def test_known_image_is_not_read_again_until_it_changes(self):
        with tempfile.TemporaryDirectory() as temporary:
            image, resources, cache_root, assets_root = fixture(Path(temporary))
            backend.launch_state(image, resources, cache_root, assets_root)
            with mock.patch.object(backend, 'digest', wraps=backend.digest) as digest:
                self.assertEqual(backend.launch_state(image, resources, cache_root, assets_root), 'ready')
                self.assertNotIn(mock.call(image), digest.call_args_list)
                image.write_bytes(b'changed disc')
                self.assertEqual(backend.launch_state(image, resources, cache_root, assets_root), 'build')
                self.assertIn(mock.call(image), digest.call_args_list)

    def test_cue_image_is_ready_only_once_prepared(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            image, resources, cache_root, assets_root = fixture(root)
            cue = root / 'disc.cue'
            cue.write_text('FILE "disc.bin" BINARY')
            self.assertEqual(backend.launch_state(cue, resources, cache_root, assets_root), 'build')
            backend.remember_disc(cue, backend.digest(image), cache_root)
            self.assertEqual(backend.launch_state(cue, resources, cache_root, assets_root), 'ready')

    def test_prepare_remembers_the_selected_image(self):
        with tempfile.TemporaryDirectory() as temporary:
            image, resources, cache_root, assets_root = fixture(Path(temporary))
            directory = next((cache_root / 'Installations').iterdir())
            with mock.patch.object(backend, 'prepare_iso', return_value=(directory, directory / 'GameData')):
                backend.prepare(image, resources, cache_root, io.StringIO())
            self.assertEqual(backend.known_disc_hash(image, cache_root), backend.digest(image))

    def test_check_action_reports_state_without_lock_or_game_changes(self):
        with tempfile.TemporaryDirectory() as temporary:
            image, resources, cache_root, assets_root = fixture(Path(temporary))
            argv = ['backend.py', '--check', '--image', str(image), '--resources', str(resources),
                    '--cache-root', str(cache_root)]
            output = io.StringIO()
            with mock.patch.object(sys, 'argv', argv), contextlib.redirect_stdout(output), \
                    mock.patch.object(backend, 'default_assets_root', return_value=assets_root), \
                    mock.patch.object(backend, 'prepare') as prepare, \
                    mock.patch.object(backend.subprocess, 'run') as launch:
                self.assertEqual(backend.main(), 0)
                prepare.assert_not_called()
                launch.assert_not_called()
            self.assertEqual(output.getvalue(), 'STATE: ready\n')
            self.assertFalse((cache_root / 'launcher.lock').exists())


if __name__ == '__main__':
    unittest.main()

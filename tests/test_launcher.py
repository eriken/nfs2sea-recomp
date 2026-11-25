"""Check private-cache invalidation without proprietary game files."""
import importlib.util
import sys
import json
import os
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest import mock
import io
import plistlib
from tools.prepare_game_data import prepare as prepare_disc

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'launcher'))

spec = importlib.util.spec_from_file_location('backend', Path(__file__).resolve().parents[1] / 'launcher/backend.py')
backend = importlib.util.module_from_spec(spec)
spec.loader.exec_module(backend)

class LauncherCacheTests(unittest.TestCase):
    def test_modified_binary_or_new_build_requires_preparation(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / 'bin').mkdir()
            binary = root / 'bin/nfs2sea'
            binary.write_bytes(b'test fixture')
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


    def test_builds_share_game_data_and_migrate_latest_legacy_state_once(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            iso = root / 'disc.iso'
            iso.write_bytes(b'disc fixture')
            iso_hash = backend.digest(iso)
            resources = root / 'resources'
            resources.mkdir()
            release = resources / 'release.json'
            installations = root / 'Installations'
            assets_root = root / 'Games' / 'NFS2SEA'

            def make_build(build_id):
                directory = installations / (iso_hash + '-' + build_id[:12])
                binary = directory / 'bin/nfs2sea'
                binary.parent.mkdir(parents=True)
                binary.write_text(build_id)
                (directory / 'installation.json').write_text(json.dumps({
                    'iso_sha256': iso_hash, 'build_id': build_id, 'binary_sha256': backend.digest(binary),
                }))
                return directory

            first = make_build('first')
            second = make_build('second')
            for directory, modified in ((first, 200), (second, 100)):
                old_data = directory / 'GameData'
                old_data.mkdir()
                marker = old_data / 'install.win'
                marker.write_text('fixture')
                save = old_data / 'save.dat'
                save.write_text(directory.name)
                art = old_data / 'FEDATA/PC/ART'
                art.mkdir(parents=True)
                (art / 'art.dat').write_text('disc artwork')
                config = old_data / 'FEDATA/PC/CONFIG'
                config.mkdir()
                (config / 'config.dat').write_text(directory.name)
                os.utime(marker, (1, 1))
                os.utime(save, (modified, modified))
                os.utime(art / 'art.dat', (1, 1))
                os.utime(config / 'config.dat', (1, 1))
            unrelated = installations / 'different-disc-third' / 'GameData'
            unrelated.mkdir(parents=True)
            (unrelated / 'install.win').write_text('different disc fixture')

            release.write_text(json.dumps({'build_id': 'second'}))
            with mock.patch.object(backend.subprocess, 'check_output') as mount:
                build, data = backend.prepare_iso(iso, resources, root, io.StringIO(), assets_root=assets_root)
                self.assertEqual(build, second)
                self.assertEqual(data, installations / iso_hash / 'GameData')
                self.assertEqual((data / 'save.dat').read_text(), first.name)
                assets = assets_root / iso_hash / 'GameData'
                self.assertEqual((data / 'FEDATA/PC/ART').resolve(), (assets / 'FEDATA/PC/ART').resolve())
                self.assertEqual((assets / 'FEDATA/PC/ART/art.dat').read_text(), 'disc artwork')
                self.assertEqual((data / 'FEDATA/PC/CONFIG/config.dat').read_text(), first.name)
                self.assertFalse((assets / 'FEDATA/PC/CONFIG').exists())
                self.assertFalse((assets / 'save.dat').exists())
                (data / 'save.dat').write_text('progress after migration')

                release.write_text(json.dumps({'build_id': 'first'}))
                self.assertEqual(backend.prepare_iso(iso, resources, root, io.StringIO(), assets_root=assets_root),
                                 (first, data))
                self.assertEqual((data / 'save.dat').read_text(), 'progress after migration')
                self.assertEqual((first / 'GameData/save.dat').read_text(), first.name)
                self.assertEqual((second / 'GameData/save.dat').read_text(), second.name)
                mount.assert_not_called()

    def test_import_and_reimport_keep_settings_and_saves_in_application_support(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            iso = root / 'disc.iso'
            iso.write_bytes(b'disc fixture')
            disc = root / 'disc'
            tracks = disc / 'GAMEDATA/TRACKS'
            tracks.mkdir(parents=True)
            (tracks / 'track.dat').write_text('disc track')
            config = disc / 'FEDATA/PC/CONFIG'
            config.mkdir(parents=True)
            (config / 'config.dat').write_text('default settings')
            for name in ('INSTALL.NFS', 'NFS2SEA.EXE', 'EACSND.DLL'):
                (disc / name).write_text(name)
            release = root / 'release.json'
            release.write_text(json.dumps({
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
                assets = assets_root / backend.digest(iso) / 'GameData'
                self.assertTrue((data / 'GAMEDATA/TRACKS').is_symlink())
                self.assertEqual((assets / 'GAMEDATA/TRACKS/track.dat').read_text(), 'disc track')
                self.assertFalse((assets / 'FEDATA/PC/CONFIG').exists())
                settings = data / 'FEDATA/PC/CONFIG/config.dat'
                self.assertEqual(settings.read_text(), 'default settings')
                settings.write_text('custom settings')
                save = data / 'session-state.dat'
                save.write_text('saved progress')
                shutil.rmtree(assets)
                backend.prepare_iso(iso, root, cache_root, io.StringIO(), assets_root=assets_root)
                self.assertEqual((data / 'GAMEDATA/TRACKS/track.dat').read_text(), 'disc track')
                self.assertEqual(settings.read_text(), 'custom settings')
                self.assertEqual(save.read_text(), 'saved progress')

    def test_interrupted_game_data_import_leaves_no_partial_installation(self):
        with tempfile.TemporaryDirectory() as temporary:
            data = Path(temporary) / 'disc' / 'GameData'
            with self.assertRaises(OSError):
                with backend.stage_game_data(data) as staged:
                    staged.mkdir()
                    (staged / 'install.win').write_text('fixture')
                    raise OSError('interrupted copy')
            self.assertFalse(data.exists())
            with backend.stage_game_data(data) as staged:
                staged.mkdir()
                (staged / 'install.win').write_text('fixture')
            self.assertTrue((data / 'install.win').is_file())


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


class VideoModeTests(unittest.TestCase):
    def test_named_window_modes_preserve_existing_sizes(self):
        for mode, scale, percent in [('original', '1', '55'), ('enhance', '2', '70'), ('enhance-2x', '3', '85')]:
            with self.subTest(mode=mode), mock.patch.dict(os.environ, {'NFS2SEA_NATIVE_RESOLUTION': '1', 'NFS2SEA_WINDOW_HEIGHT_PERCENT': '99'}):
                env = backend.video_environment(mode, 3, True)
                self.assertEqual(env['NFS2SEA_RENDER_SCALE'], scale)
                self.assertEqual(env['NFS2SEA_FULLSCREEN'], '0')
                self.assertEqual(env['NFS2SEA_NATIVE_RESOLUTION'], '0')
                self.assertEqual(env['NFS2SEA_WINDOW_HEIGHT_PERCENT'], percent)

    def test_native_uses_fullscreen_drawable_and_clears_window_preset(self):
        with mock.patch.dict(os.environ, {'NFS2SEA_WINDOW_HEIGHT_PERCENT': '55'}):
            env = backend.video_environment('native')
        self.assertEqual(env['NFS2SEA_FULLSCREEN'], '1')
        self.assertEqual(env['NFS2SEA_NATIVE_RESOLUTION'], '1')
        self.assertNotIn('NFS2SEA_WINDOW_HEIGHT_PERCENT', env)

    def test_legacy_cli_options_keep_their_existing_rendering(self):
        env = backend.video_environment(None, 2, True)
        self.assertEqual(env['NFS2SEA_RENDER_SCALE'], '2')
        self.assertEqual(env['NFS2SEA_FULLSCREEN'], '1')
        self.assertEqual(env['NFS2SEA_NATIVE_RESOLUTION'], '0')
        self.assertNotIn('NFS2SEA_WINDOW_HEIGHT_PERCENT', env)

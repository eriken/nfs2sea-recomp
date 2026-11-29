"""Disk images must preserve the package and always detach after auditing."""
import importlib.util
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]


def load(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tools' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


packager = load('package_dmg')
auditor = load('audit_release')


class DiskImageTests(unittest.TestCase):
    def test_stages_installer_without_changing_original(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / 'release'
            (source / 'NFS II SE Launcher.app').mkdir(parents=True)
            (source / 'README.txt').write_text('build notes')
            (source / 'release-manifest.json').write_text('{}')
            def create(args, check):
                staging = Path(args[args.index('-srcfolder') + 1])
                self.assertTrue((staging / 'NFS II SE Launcher.app').is_dir())
                self.assertEqual((staging / 'Applications').readlink(), Path('/Applications'))
                self.assertEqual({entry.name for entry in staging.iterdir()},
                                 {'NFS II SE Launcher.app', 'Applications'})
                self.assertIn('UDZO', args)
                self.assertTrue(check)
            with patch.object(packager.subprocess, 'run', side_effect=create):
                packager.package(source, root / 'launcher.dmg', 'Launcher test')
            self.assertFalse((source / 'Applications').exists())
            self.assertEqual((source / 'README.txt').read_text(), 'build notes')
            self.assertEqual((source / 'release-manifest.json').read_text(), '{}')

    def test_does_not_overwrite_existing_download(self):
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / 'launcher.dmg'
            output.write_text('keep')
            with self.assertRaises(ValueError):
                packager.package(Path(temp), output, 'Launcher test')
            self.assertEqual(output.read_text(), 'keep')

    def test_mounted_image_is_audited_and_detached_on_failure(self):
        manifest = Path('release-manifest.json')
        for fails in (False, True):
            commands = []
            mount = None
            def run(args, check):
                nonlocal mount
                commands.append(args)
                if 'attach' in args:
                    self.assertIn('-readonly', args)
                    self.assertIn('-nobrowse', args)
                    mount = Path(args[args.index('-mountpoint') + 1])
                    (mount / 'Applications').symlink_to('/Applications', target_is_directory=True)
                    (mount / 'NFS II SE Launcher.app').mkdir()
            with patch.object(auditor.subprocess, 'run', side_effect=run), \
                 patch.object(auditor, 'audit', side_effect=ValueError('bad manifest') if fails else None) as audit:
                if fails:
                    with self.assertRaisesRegex(ValueError, 'bad manifest'):
                        auditor.audit_disk_image(Path('test.dmg'), manifest)
                else:
                    auditor.audit_disk_image(Path('test.dmg'), manifest)
                audit.assert_called_once_with(mount, manifest)
            self.assertEqual([args[1] for args in commands], ['verify', 'attach', 'detach'])

    def test_mounted_image_rejects_extra_files_with_external_manifest(self):
        def run(args, check):
            if 'attach' in args:
                mount = Path(args[args.index('-mountpoint') + 1])
                (mount / 'Applications').symlink_to('/Applications', target_is_directory=True)
                (mount / 'NFS II SE Launcher.app').mkdir()
                (mount / 'release-manifest.json').write_text('{}')
        with patch.object(auditor.subprocess, 'run', side_effect=run) as command, \
             patch.object(auditor, 'audit') as audit:
            with self.assertRaisesRegex(ValueError, 'Expected only the launcher'):
                auditor.audit_disk_image(Path('test.dmg'), Path('external.json'))
            audit.assert_not_called()
            self.assertEqual(command.call_args.args[0][1], 'detach')

    def test_failed_mount_does_not_attempt_audit_or_detach(self):
        def run(args, check):
            if 'attach' in args:
                raise subprocess.CalledProcessError(1, args)
        with patch.object(auditor.subprocess, 'run', side_effect=run) as command, \
             patch.object(auditor, 'audit') as audit:
            with self.assertRaises(subprocess.CalledProcessError):
                auditor.audit_disk_image(Path('bad.dmg'))
            audit.assert_not_called()
            self.assertEqual(command.call_count, 2)

#!/usr/bin/env python3
"""Audit the actual distributable, not just the source repository."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
import zipfile

FORBIDDEN = {'.ico', '.iso', '.cue', '.bin', '.exe', '.dll', '.qfs', '.fsh', '.viv', '.bnk', '.mus', '.asf', '.dat', '.eng', '.fre', '.ger'}
ALLOWED_NATIVE = {'Contents/MacOS/NFS2SEALauncher', 'Contents/Frameworks/libSDL3.0.dylib',
                  'Contents/Resources/Python/capstone/lib/libcapstone.dylib', 'Contents/Resources/Runtime/libnfs_core.a'}
MAGIC = (b'\xcf\xfa\xed\xfe', b'\xce\xfa\xed\xfe', b'\xca\xfe\xba\xbe', b'!<arch>\n')


def audit(folder, manifest_path=None):
    app = folder / 'NFS II SE Launcher.app'
    actual = {str(p.relative_to(folder)) for p in folder.rglob('*') if p.is_file()}
    if manifest_path is None:
        manifest_path = folder / 'release-manifest.json'
        actual.discard(manifest_path.name)
    manifest = json.loads(manifest_path.read_text())
    if actual != set(manifest):
        raise ValueError('Release file list does not match its manifest.')
    for name, expected in manifest.items():
        path = folder / name
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError('Checksum mismatch: ' + name)
        if path.suffix.lower() in FORBIDDEN or any(part.lower() in {'gamedata', 'fedata', 'generated', 'disassembly'} for part in path.parts):
            raise ValueError('Game-derived content in release: ' + name)
        if path.suffix in {'.cpp', '.mm', '.h'} and re.search(rb'Application::s_[A-Za-z_]+Segment\s*\[', data):
            raise ValueError('Embedded game executable segment: ' + name)
        if path.suffix.lower() in {'.png', '.bmp', '.icns'} and str(path.relative_to(app)) not in {
            'Contents/Resources/Launcher.png', 'Contents/Resources/Launcher.bmp', 'Contents/Resources/Launcher.icns'}:
            raise ValueError('Unexpected artwork in release: ' + name)
        if data.startswith(b'MZ'):
            raise ValueError('Windows executable in release: ' + name)
        if data.startswith(MAGIC):
            relative = str(path.relative_to(app))
            if relative not in ALLOWED_NATIVE:
                raise ValueError('Unexpected native binary: ' + name)
            arches = subprocess.check_output(['/usr/bin/lipo', '-archs', str(path)], text=True)
            if 'arm64' not in arches:
                raise ValueError('ARM64 support missing: ' + name)
    archive = app / 'Contents/Resources/Runtime/libnfs_core.a'
    symbols = subprocess.check_output(['/usr/bin/nm', '-g', str(archive)], stderr=subprocess.DEVNULL)
    if b'_ZN7nfs2sea11Application' in symbols or b'_ZN6eacsnd' in symbols:
        raise ValueError('Generated game code in runtime archive.')
    subprocess.run(['/usr/bin/codesign', '--verify', '--deep', '--strict', str(app)], check=True)
    print('Release audit passed: ARM64 launcher/runtime only; no game inputs or generated game translation.')


def audit_disk_image(image, manifest_path=None):
    subprocess.run(['/usr/bin/hdiutil', 'verify', str(image)], check=True)
    with tempfile.TemporaryDirectory() as temp:
        mount = Path(temp) / 'volume'
        mount.mkdir()
        subprocess.run(['/usr/bin/hdiutil', 'attach', '-readonly', '-nobrowse', '-noautoopen',
                        '-mountpoint', str(mount), str(image)], check=True)
        try:
            applications = mount / 'Applications'
            if not applications.is_symlink() or applications.readlink() != Path('/Applications'):
                raise ValueError('Expected an Applications shortcut in the disk image.')
            for path in mount.rglob('*'):
                if path.is_symlink() and path != applications:
                    raise ValueError('Unexpected symbolic link in disk image: ' + str(path.relative_to(mount)))
            if manifest_path is None and (mount / 'release-manifest.json').is_file():
                audit(mount)
            else:
                if {entry.name for entry in mount.iterdir()} != {'NFS II SE Launcher.app', 'Applications'}:
                    raise ValueError('Expected only the launcher and Applications shortcut in the disk image.')
                audit(mount, manifest_path or image.with_suffix('') / 'release-manifest.json')
        finally:
            subprocess.run(['/usr/bin/hdiutil', 'detach', str(mount)], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--directory', type=Path)
    group.add_argument('--archive', type=Path, help='Audit an older ZIP release.')
    group.add_argument('--disk-image', type=Path)
    parser.add_argument('--manifest', type=Path, help='External manifest for auditing a disk image.')
    args = parser.parse_args()
    if args.manifest and not args.disk_image:
        parser.error('--manifest requires --disk-image')
    if args.directory:
        audit(args.directory.resolve())
    elif args.disk_image:
        audit_disk_image(args.disk_image.resolve(), args.manifest)
    else:
        with tempfile.TemporaryDirectory() as temp:
            with zipfile.ZipFile(args.archive) as archive:
                for name in archive.namelist():
                    path = Path(name)
                    if path.is_absolute() or '..' in path.parts:
                        raise ValueError('Unsafe archive path.')
            subprocess.run(['/usr/bin/ditto', '-x', '-k', str(args.archive), temp], check=True)
            roots = [p for p in Path(temp).iterdir() if p.is_dir() and p.name != '__MACOSX']
            if len(roots) != 1:
                raise ValueError('Expected one release folder.')
            audit(roots[0])

if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Create a compressed macOS installer disk image from an audited release folder."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


def package(directory, output, volume_name):
    if output.exists():
        raise ValueError('Disk image output already exists: ' + str(output))
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temp:
        staging = Path(temp) / 'image'
        app = directory / 'NFS II SE Launcher.app'
        staging.mkdir()
        shutil.copytree(app, staging / app.name, symlinks=True)
        (staging / 'Applications').symlink_to('/Applications', target_is_directory=True)
        subprocess.run(['/usr/bin/hdiutil', 'create', '-srcfolder', str(staging),
                        '-volname', volume_name, '-format', 'UDZO', str(output)], check=True)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--directory', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--volume-name', required=True)
    args = parser.parse_args()
    print(package(args.directory.resolve(), args.output.resolve(), args.volume_name))


if __name__ == '__main__':
    main()

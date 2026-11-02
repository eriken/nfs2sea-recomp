#!/usr/bin/env python3
"""Copy a mounted SE disc's files into a private, writable runtime directory."""
import argparse
from pathlib import Path
import shutil


def find(directory, name):
    matches = [p for p in directory.iterdir() if p.name.casefold() == name.casefold()]
    if len(matches) != 1:
        raise ValueError(f'Expected one {name} in {directory}')
    return matches[0]


def prepare(cd_root, output):
    cd_root, output = cd_root.resolve(), output.resolve()
    if output.exists():
        raise ValueError('Output already exists; choose a new directory to preserve settings and saves.')
    if output.is_relative_to(cd_root):
        raise ValueError('Output must be outside the source disc directory.')
    directories = [find(cd_root, name) for name in ('FEDATA', 'GAMEDATA')]
    files = [find(cd_root, name) for name in ('NFS2SEA.EXE', 'EACSND.DLL')]
    install = find(cd_root, 'INSTALL.NFS')
    output.mkdir(parents=True)
    for source in directories:
        shutil.copytree(source, output / source.name)
    for source in files:
        shutil.copy2(source, output / source.name)
    shutil.copy2(install, output / 'install.win')
    for target in output.rglob('*'):
        target.chmod(0o755 if target.is_dir() else 0o644)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cd-root', required=True, type=Path)
    parser.add_argument('--output', type=Path, default=Path(__file__).resolve().parents[1] / 'local/GameData')
    args = parser.parse_args()
    try:
        output = prepare(args.cd_root, args.output)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f'Prepared private game files at {output}. Do not add them to Git.')

if __name__ == '__main__':
    main()

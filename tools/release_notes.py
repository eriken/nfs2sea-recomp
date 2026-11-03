#!/usr/bin/env python3
"""Select one version from the changelog for a GitHub release."""
import argparse
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]


def release_notes(document, tag):
    version = tag.removeprefix('v')
    heading = f'## Changes in {version}'
    sections = re.split(r'(?m)(?=^## )', document)
    matches = [s.strip() for s in sections if s.splitlines()[0:1] == [heading]]
    if len(matches) != 1:
        raise ValueError(f'Expected exactly one changelog entry for {tag}; found {len(matches)}')
    common = [s.strip() for s in sections if s.startswith('## Installation and requirements\n')]
    if len(common) != 1:
        raise ValueError('Expected exactly one installation and requirements section')
    return matches[0] + '\n\n' + common[0] + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tag')
    parser.add_argument('--source', type=Path, default=ROOT / 'docs/release-notes.md')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.write_text(release_notes(args.source.read_text(), args.tag))


if __name__ == '__main__':
    main()

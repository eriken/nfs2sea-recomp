"""Release publishing must select the tag and reject missing notes."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('release_notes', Path(__file__).resolve().parents[1] / 'tools/release_notes.py')
notes = importlib.util.module_from_spec(spec)
spec.loader.exec_module(notes)


class ReleaseNotesTests(unittest.TestCase):
    document = "## Changes in 2.0\n\nNew feature.\n\n## Changes in 1.0\n\nOlder change.\n\n## Installation and requirements\n\nRequires a disc.\n"

    def test_selects_tag_without_installation(self):
        body = notes.release_notes(self.document, 'v2.0')
        self.assertEqual(body, 'New feature.\n')
        self.assertNotIn('Changes in', body)
        self.assertNotIn('Requires a disc.', body)
        self.assertNotIn('Installation and requirements', body)
        self.assertNotIn('Older change.', body)
        self.assertIn('Older change.', notes.release_notes(self.document, '1.0'))

    def test_missing_or_duplicate_version_fails(self):
        for document, tag in [(self.document, 'v3.0'), (self.document + '## Changes in 2.0\nDuplicate.\n', 'v2.0')]:
            with self.assertRaises(ValueError):
                notes.release_notes(document, tag)

    def test_changelog_needs_no_requirements_section(self):
        self.assertEqual(notes.release_notes('## Changes in 2.0\nNew feature.\n', 'v2.0'),
                         'New feature.\n')

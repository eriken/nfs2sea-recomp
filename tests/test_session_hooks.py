"""Session restoration must precede menu backups and retain event continuation."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('generate', Path(__file__).resolve().parents[1] / 'tools/generate.py')
generate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generate)
TARGETS = [
    'void Application::sub_40f5a0(WinApplication* app, x86::CPU& cpu)\n{',
    '    // 00407fee  e81def0100             -call 0x426f10',
    '    // 0040817f  e8fc210100             -call 0x41a380',
    '    // 00408189  8b1d28024d00           -mov ebx, dword ptr [0x4d0228]',
    'void Application::sub_410e20(WinApplication* app, x86::CPU& cpu)\n{',
    '    // 0040f6d1  803d9c0c510000         +cmp byte ptr [0x510c9c], 0',
    'void Application::sub_40eb00(WinApplication* app, x86::CPU& cpu)\n{',
]

class SessionHookTests(unittest.TestCase):
    def test_restore_precedes_menu_backups_and_resume_bypasses_reset(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / 'fixture.cpp'
            path.write_text('\n'.join(TARGETS) + '\noriginal();\nL_0x00408189:\n')
            generate.install_session_hooks(root)
            result = path.read_text()
            self.assertLess(result.index('GameSessionMenu sessionMenu'), result.index(TARGETS[1]))
            self.assertLess(result.index('gameSession().save(app, true)'), result.index(TARGETS[1]))
            self.assertLess(result.index('goto L_0x00408189'), result.index(TARGETS[2]))
            self.assertIn('original();', result)
            self.assertIn('GameSessionMenuUpdate tournamentMenu(app)', result)
            self.assertIn('preserveModeChange(app, cpu.eax)', result)
            self.assertLess(result.index('gameSession().afterMenu(app)'), result.index(TARGETS[5]))

    def test_missing_or_ambiguous_map_does_not_edit_sources(self):
        for targets in (TARGETS[:-1], TARGETS + [TARGETS[0]]):
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                path = root / 'fixture.cpp'
                original = '\n'.join(targets)
                path.write_text(original)
                with self.assertRaises(RuntimeError):
                    generate.install_session_hooks(root)
                self.assertEqual(path.read_text(), original)

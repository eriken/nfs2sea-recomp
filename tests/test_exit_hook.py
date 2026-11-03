"""The private translation must receive one narrowly scoped exit hook."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('generate', Path(__file__).resolve().parents[1] / 'tools/generate.py')
generate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generate)

class ExitHookTests(unittest.TestCase):
    def test_hook_preserves_original_dialog_fallback(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / 'fixture.cpp'
            original = 'void Application::sub_401ae0(WinApplication* app, x86::CPU& cpu)\n{\n    originalDialog();\n}\n'
            source.write_text(original)
            generate.install_exit_dialog_hook(root)
            result = source.read_text()
            self.assertEqual(result.count('handleSystemExitDialog(app, cpu)'), 1)
            self.assertLess(result.index('handleSystemExitDialog'), result.index('originalDialog'))
            self.assertIn('originalDialog();', result)

    def test_missing_or_ambiguous_target_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            with self.assertRaises(RuntimeError):
                generate.install_exit_dialog_hook(root)
            routine = 'void Application::sub_401ae0(WinApplication* app, x86::CPU& cpu)\n{\n}\n'
            for name in ('first.cpp', 'second.cpp'):
                (root / name).write_text(routine)
            with self.assertRaises(RuntimeError):
                generate.install_exit_dialog_hook(root)

class ProjectionHookTests(unittest.TestCase):
    def test_projection_hook_preserves_original_routine(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)
            path=root/'fixture.cpp'
            path.write_text('void Application::sub_431e20(WinApplication* app, x86::CPU& cpu)\n{\n    originalProjection();\n}\nvoid Application::sub_427530(WinApplication* app, x86::CPU& cpu)\n{\n}\n    // 004288f8  8b5304                 -mov edx, dword ptr [ebx + 4]\n')
            generate.install_widescreen_hook(root)
            result=path.read_text()
            self.assertEqual(result.count('RaceProjectionHook widescreenProjection(app, cpu)'),1)
            self.assertIn('originalProjection();',result)
    def test_missing_projection_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(RuntimeError): generate.install_widescreen_hook(Path(directory))

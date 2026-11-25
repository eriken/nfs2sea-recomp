"""Native menus must detect fresh taps before applying held-input repeat delays."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('generate', Path(__file__).resolve().parents[1] / 'tools/generate.py')
generate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generate)

TARGETS = [
    '    // 00405900  31c0                   -xor eax, eax',
    '    // 00405950  52                     -push edx',
    '    // 004043f8  39d8                   +cmp eax, ebx',
    '    // 00405a94  85c0                   +test eax, eax',
    'L_0x00475fc9:',
    'void Application::sub_424ce0(WinApplication* app, x86::CPU& cpu)\n{',
]

class GamepadHookTests(unittest.TestCase):
    def test_controller_claim_precedes_rendering_and_keyboard_reads(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for index, target in enumerate(TARGETS):
                (root / f'part{index}.cpp').write_text(target + '\noriginal_code();\n')
            generate.install_input_hooks(root)
            for index in (0, 1):
                result = (root / f'part{index}.cpp').read_text()
                self.assertEqual(result.count('Gamepad::menuInputPressed()'), 1)
                self.assertLess(result.index('menuInputPressed()'), result.index(TARGETS[index]))
                self.assertIn('app->getMemory<x86::reg32>(0x5615c4) - 1', result)
                self.assertIn('original_code();', result)
            pointer = (root / 'part5.cpp').read_text()
            self.assertIn(TARGETS[5] + '\n    if (app->getMemory<x86::reg32>(0x4d2b44)) win32::Mouse::markMenuFrame();',
                          pointer)

    def test_missing_or_duplicate_menu_target_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / 'fixture.cpp'
            source.write_text('\n'.join(TARGETS[1:]))
            with self.assertRaises(RuntimeError):
                generate.install_input_hooks(root)
            source.write_text('\n'.join(TARGETS + [TARGETS[0]]))
            with self.assertRaises(RuntimeError):
                generate.install_input_hooks(root)

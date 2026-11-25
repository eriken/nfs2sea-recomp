#!/usr/bin/env python3
"""Generate the 3dfx executable translation locally from user-supplied files."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'disasm'))
EXPECTED_EXE = '1155f0a49058509184584667ee7389803cacec024d00fce8be972b619c8574b0'
EXPECTED_SOUND = '1847ad1970f6959f4cc406dc0f755b6d096a0bada4954a6e2da9a34543943e64'

DATA_SEGMENTS = [(0x401004,0x401080),(0x405d30,0x405da0),(0x409e00,0x40a0a0),(0x40eae0,0x40eaf0),(0x411030,0x411040),(0x4119a0,0x411be0),(0x4131b0,0x4131c0),(0x414bb0,0x414d00),(0x419f50,0x419fe0),(0x41b7a0,0x41b8e0),(0x41fb54,0x41fb70),(0x436800,0x4368d0),(0x4495f0,0x449750),(0x462b90,0x462bf0),(0x4734c0,0x4734e0),(0x474550,0x474590),(0x477900,0x4779a0),(0x49aa15,0x49aa84),(0x4c2bb0,0x4c2f18)]
DATA_SEGMENTS.append((0x42e240,0x42e310))
DATA_SEGMENTS.append((0x475a80,0x475ad0))
DATA_SEGMENTS.append((0x4c3300,0x4c3400))
DATA_SEGMENTS.append((0x47b800,0x47b8b0))
DATA_SEGMENTS.append((0x423340,0x423380))
DATA_SEGMENTS.append((0x440430,0x440520))
DATA_SEGMENTS.sort()

def install_widescreen_hook(generated):
    hooks = {
        'void Application::sub_431e20(WinApplication* app, x86::CPU& cpu)\n{':
            '\n    win32::RaceProjectionHook widescreenProjection(app, cpu);',
        'void Application::sub_427530(WinApplication* app, x86::CPU& cpu)\n{':
            '\n    win32::RaceDrawListHook widescreenDrawList(app, cpu);',
        '    // 004288f8  8b5304                 -mov edx, dword ptr [ebx + 4]':
            None,
    }
    sources = {path: path.read_text() for path in generated.glob('*.cpp')}
    targets = []
    for signature, insertion in hooks.items():
        matches = [path for path, source in sources.items() if signature in source]
        if len(matches) != 1 or sources[matches[0]].count(signature) != 1:
            raise RuntimeError('Expected exactly one supported widescreen hook target.')
        targets.append((matches[0], signature, insertion))
    # Validate every address-map target before editing any generated source.
    for path, signature, insertion in targets:
        replacement = signature + insertion if insertion else '    win32::selectRaceDrawCommand(app, cpu.ebx);\n' + signature
        sources[path] = sources[path].replace(signature, replacement, 1)
    for path in {target[0] for target in targets}:
        source = sources[path]
        if '#include <lib/widescreen.h>' not in source:
            source = '#include <lib/widescreen.h>\n' + source
        path.write_text(source)



def install_playback_skip(generated, target, continuation, setting):
    matches = []
    for path in generated.glob('*.cpp'):
        source = path.read_text()
        if target in source:
            matches.append((path, source))
    if len(matches) != 1 or matches[0][1].count(target) != 1:
        raise RuntimeError(f'Expected exactly one supported playback hook target for {setting}.')
    path, source = matches[0]
    if source.count(continuation + ':') != 1:
        raise RuntimeError(f'Expected exactly one supported playback continuation for {setting}.')
    guard = (
        '    {\n'
        f'        const char* disabled = std::getenv("{setting}");\n'
        f'        if (disabled && std::strcmp(disabled, "1") == 0) goto {continuation};\n'
        '    }\n'
    )
    path.write_text('#include <cstdlib>\n#include <cstring>\n' + source.replace(target, guard + target, 1))


def install_input_hooks(generated):
    hooks = {
        # Claim controller input before rendering or reading keyboard events. Otherwise
        # a synthetic arrow can be handled first and the same stick movement can
        # bypass the native repeat timer on the next iteration.
        '    // 00405900  31c0                   -xor eax, eax':
            '    if (win32::Gamepad::menuInputPressed())\n'
            '        app->getMemory<x86::reg32>(0x4cffb4) = app->getMemory<x86::reg32>(0x5615c4) - 1;\n{}',
        '    // 00405950  52                     -push edx':
            '    if (win32::Gamepad::menuInputPressed())\n'
            '        app->getMemory<x86::reg32>(0x4cffb4) = app->getMemory<x86::reg32>(0x5615c4) - 1;\n{}',
        # The original binding loop treats a full 16-bit mask as -1.
        '    // 004043f8  39d8                   +cmp eax, ebx':
            '    cpu.ebx = win32::Gamepad::directInputButtonCount;\n{}',
        # Both menu routines poll controller buttons directly.
        '    // 00405a94  85c0                   +test eax, eax':
            '    cpu.eax = win32::Gamepad::isMenuConfirmPressed(cpu.ecx);\n{}',
        'L_0x00475fc9:':
            '{}\n    cpu.flags.zf = !win32::Gamepad::isMenuConfirmPressed(cpu.esi);',
        # The native pointer is drawn only when its menu artwork is available.
        'void Application::sub_424ce0(WinApplication* app, x86::CPU& cpu)\n{':
            '{}\n    if (app->getMemory<x86::reg32>(0x4d2b44)) win32::Mouse::markMenuFrame();',
    }
    sources = {path: path.read_text() for path in generated.glob('*.cpp')}
    changed = set()
    for target, replacement in hooks.items():
        matches = [path for path, source in sources.items() if target in source]
        if len(matches) != 1 or sources[matches[0]].count(target) != 1:
            raise RuntimeError(f'Expected exactly one supported input hook at {target.strip()}.')
        path = matches[0]
        sources[path] = sources[path].replace(target, replacement.format(target), 1)
        changed.add(path)
    for path in changed:
        path.write_text('#include <lib/gamepad.h>\n' + sources[path])


def install_session_hooks(generated):
    hooks = {
        # Native visibility is recalculated after every setup change. Apply the
        # Tournament restriction on every return, after that native work.
        'void Application::sub_40eb00(WinApplication* app, x86::CPU& cpu)\n{':
            '{}\n    win32::GameSessionMenuUpdate tournamentMenu(app);',
        # Suspend a local mode instead of asking to destroy its tournament.
        'void Application::sub_410e20(WinApplication* app, x86::CPU& cpu)\n{':
            '{}\n    if (app->gameSession().preserveModeChange(app, cpu.eax)) {\n'
            '        cpu.eax = 1; cpu.esp += 4; return;\n    }',
        # Run after the dispatcher rolls back Cancel, before its next backup.
        '    // 0040f6d1  803d9c0c510000         +cmp byte ptr [0x510c9c], 0':
            '    app->gameSession().afterMenu(app);\n{}',
        # Restore before the frontend takes its Cancel/Back configuration copies.
        'void Application::sub_40f5a0(WinApplication* app, x86::CPU& cpu)\n{':
            '{}\n    win32::GameSessionMenu sessionMenu(app, cpu.eax);',
        # Results/quit processing updates standings after its menu dispatcher exits.
        '    // 00407fee  e81def0100             -call 0x426f10':
            '    app->gameSession().save(app, true);\n{}',
        # Includes the native between-round knockout advance and newly created
        # tournament state, which happen after leaving the main menu dispatcher.
        '    // 00408189  8b1d28024d00           -mov ebx, dword ptr [0x4d0228]':
            '    app->gameSession().save(app);\n{}',
        # Starting from a restored tournament must retain its round and scores.
        # Changing mode or starting a new event clears this pointer natively.
        '    // 0040817f  e8fc210100             -call 0x41a380':
            '    if (app->getMemory<x86::reg32>(0x4d54d4) == 0x5108a8) goto L_0x00408189;\n{}',
    }
    sources = {path: path.read_text() for path in generated.glob('*.cpp')}
    targets = []
    for target, replacement in hooks.items():
        matches = [path for path, source in sources.items() if target in source]
        if len(matches) != 1 or sources[matches[0]].count(target) != 1:
            raise RuntimeError('Expected exactly one supported race session hook target: ' + target)
        targets.append((matches[0], target, replacement))
    for path, target, replacement in targets:
        sources[path] = sources[path].replace(target, replacement.replace('{}', target), 1)
    for path in {item[0] for item in targets}:
        path.write_text('#include <lib/gamesession.h>\n' + sources[path])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', required=True, type=Path, help='Original NFS2SEA.EXE (3dfx version)')
    parser.add_argument('--sound-dll', required=True, type=Path, help='Original EACSND.DLL')
    parser.add_argument('--output', type=Path, default=ROOT / 'generated')
    args = parser.parse_args()
    executable, sound_dll = args.exe.resolve(), args.sound_dll.resolve()
    for path, expected in [(executable, EXPECTED_EXE), (sound_dll, EXPECTED_SOUND)]:
        if not path.is_file():
            parser.error(f'File not found: {path}')
        if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            parser.error(f'Unsupported revision: {path.name}. The current address map supports the documented September 1997 SE executable and sound DLL only.')
    from disasm import disassembler, dll, pefile
    from capstone import x86
    output = args.output.resolve()
    if output == ROOT or ROOT.is_relative_to(output):
        parser.error('Choose a dedicated generated-output directory, not the repository or one of its parents.')
    output.mkdir(parents=True, exist_ok=True)
    previous_manifest = output / 'generation.json'
    old_files = json.loads(previous_manifest.read_text()).get('files', []) if previous_manifest.exists() else []
    previous_cwd = Path.cwd()
    os.chdir(output)
    try:
        application = disassembler.disassemble('nfs2sea', str(executable), DATA_SEGMENTS, known_subroutines=[0x4925f4], split_instructions=[0x4981c2,0x4981f7,0x4a2af0])
        # Recover callbacks stored as relocated immediate pointers, including entries
        # hidden behind alignment padding that are never reached by a direct CALL.
        pe = pefile.PE(str(executable))
        relocations = {entry.rva for block in pe.DIRECTORY_ENTRY_BASERELOC for entry in block.entries if entry.type == 3}
        callbacks = {0x4925f4, 0x43be30}
        for routine in application.subroutines:
            for instruction in routine.instructions:
                if instruction.size and instruction.mnemonic in ('mov', 'push'):
                    for operand in instruction.operands:
                        if operand.type == x86.X86_OP_IMM and application.is_code_address(operand.imm):
                            if instruction.address - pe.OPTIONAL_HEADER.ImageBase + instruction.imm_offset in relocations:
                                callbacks.add(operand.imm)
        instruction_addresses = {instruction.address for routine in application.subroutines for instruction in routine.instructions if instruction.size}
        callbacks &= instruction_addresses
        print('Discovered callback entries:', len(callbacks))
        application.split_subroutines(sorted(callbacks))
        eacsnd = disassembler.disassemble('eacsnd', str(sound_dll), type=dll.DLL, rebase_after=application)
        application.write(thread_segments=[0x482335,0x4862ed,0x48186e,0x4228f6], dlls=[eacsnd])
    finally:
        os.chdir(previous_cwd)
    generated = output / 'src/nfs2sea/disassembly'
    install_widescreen_hook(generated)
    install_input_hooks(generated)
    install_session_hooks(generated)
    # Follow the original menu path taken before the idle timeout.
    install_playback_skip(generated, '    // 0040d731  e86a7fffff             -call 0x4056a0',
                          'L_0x0040dac8', 'NFS2SEA_DISABLE_IDLE_DEMO')
    # Bypass the title movie and its audio setup, then continue startup.
    install_playback_skip(generated, '    // 004081e8  e813c50600             -call 0x474700',
                          'L_0x004081fc', 'NFS2SEA_SKIP_INTRO')
    files = sorted(str(p.relative_to(output)) for p in generated.iterdir() if p.suffix in ('.cpp', '.h'))
    # Remove only stale source files listed by our own prior manifest.
    for relative in old_files:
        stale = (output / relative).resolve()
        if relative not in files and stale.parent == generated.resolve() and stale.suffix in ('.cpp', '.h'):
            stale.unlink(missing_ok=True)
    previous_manifest.write_text(json.dumps({'target': 'nfs2sea', 'executable_sha256': EXPECTED_EXE, 'sound_sha256': EXPECTED_SOUND, 'files': files}, indent=2) + '\n')
    print(f'Generated {len(files)} source files in {generated}. Keep these files local.')

if __name__ == '__main__':
    main()

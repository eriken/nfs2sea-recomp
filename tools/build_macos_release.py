#!/usr/bin/env python3
"""Build an ISO-free macOS ARM64 launcher distribution."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SDL_COMMIT = '829a65d769d935c4852f8159e964312c0957260a'  # SDL release-3.4.18


def run(args):
    subprocess.run([str(arg) for arg in args], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--version', default='0.1.0-dev')
    parser.add_argument('--build-id', default=None)
    parser.add_argument('--sdl-source', type=Path)
    args = parser.parse_args()
    build_id = args.build_id or subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()
    work = ROOT / 'build-release'
    work.mkdir(exist_ok=True)
    source = args.sdl_source.resolve() if args.sdl_source else work / 'SDL'
    if not source.exists():
        run(['git', 'clone', 'https://github.com/libsdl-org/SDL.git', source])
        run(['git', '-C', source, 'checkout', SDL_COMMIT])
    revision = subprocess.check_output(['git', '-C', source, 'rev-parse', 'HEAD'], text=True).strip()
    if revision != SDL_COMMIT:
        raise ValueError('SDL source does not match the pinned release commit.')
    sdl_prefix = work / 'sdl-install'
    run(['cmake', '-S', source, '-B', work / 'sdl-build', '-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_OSX_ARCHITECTURES=arm64', '-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0',
         '-DCMAKE_INSTALL_PREFIX=' + str(sdl_prefix), '-DSDL_SHARED=ON', '-DSDL_STATIC=OFF',
         '-DSDL_TESTS=OFF', '-DSDL_TEST_LIBRARY=OFF', '-DSDL_EXAMPLES=OFF'])
    run(['cmake', '--build', work / 'sdl-build', '--parallel', '4'])
    run(['cmake', '--install', work / 'sdl-build'])
    # Compile only handwritten runtime code. No game file is supplied to this build.
    runtime = work / 'runtime'
    run(['cmake', '-S', ROOT, '-B', runtime, '-DBUILD_GAME=OFF', '-DBUILD_GRAPHICS_TESTS=ON', '-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_OSX_ARCHITECTURES=arm64', '-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0',
         '-DCMAKE_PREFIX_PATH=' + str(sdl_prefix)])
    run(['cmake', '--build', runtime, '--parallel', '4'])
    run(['ctest', '--test-dir', runtime, '--output-on-failure'])
    run([sys.executable, ROOT / 'tools/package_macos.py', '--build', runtime, '--sdl-prefix', sdl_prefix,
         '--version', args.version, '--build-id', build_id])
    folder = ROOT / 'dist' / ('nfs2sea-launcher-' + args.version + '-macos-arm64')
    run([sys.executable, ROOT / 'tools/audit_release.py', '--directory', folder])
    image = folder.parent / (folder.name + '.dmg')
    run([sys.executable, ROOT / 'tools/package_dmg.py', '--directory', folder,
         '--output', image, '--volume-name', 'NFS II SE Launcher ' + args.version])
    run([sys.executable, ROOT / 'tools/audit_release.py', '--disk-image', image])
    (ROOT / 'dist/SHA256SUMS').write_text(hashlib.sha256(image.read_bytes()).hexdigest() + '  ' + image.name + '\n')
    print('Release ready:', image)

if __name__ == '__main__':
    main()

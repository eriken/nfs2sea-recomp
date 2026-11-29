#!/usr/bin/env python3
"""Build an ISO-free macOS ARM64 launcher distribution."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SDL_COMMIT = '829a65d769d935c4852f8159e964312c0957260a'  # SDL release-3.4.18


def run(args):
    subprocess.run([str(arg) for arg in args], check=True)


def notarize(image, profile, keychain=None):
    command = ['/usr/bin/xcrun', 'notarytool']
    credentials = ['--keychain-profile', profile]
    if keychain:
        credentials += ['--keychain', str(keychain)]
    result = subprocess.check_output([*command, 'submit', str(image), *credentials,
                                      '--wait', '--output-format', 'json'], text=True)
    submission = json.loads(result)
    print(f"Apple notarization submission {submission['id']}: {submission['status']}", flush=True)
    if submission['status'] != 'Accepted':
        run([*command, 'log', submission['id'], *credentials])
        raise SystemExit('Apple did not accept the disk image.')
    run(['/usr/bin/xcrun', 'stapler', 'staple', image])
    run(['/usr/bin/xcrun', 'stapler', 'validate', image])


def finalize_image(image, signed, profile, keychain, manifest=None):
    if signed:
        run(['/usr/bin/codesign', '--verify', '--strict', image])
    audit = [sys.executable, ROOT / 'tools/audit_release.py', '--disk-image', image]
    if manifest is not None:
        audit += ['--manifest', manifest]
    run(audit)
    if profile:
        notarize(image, profile, keychain)
        run(['/usr/bin/codesign', '--verify', '--strict', image])
    (image.parent / 'SHA256SUMS').write_text(hashlib.sha256(image.read_bytes()).hexdigest() + '  ' + image.name + '\n')
    if signed and not profile:
        print('Signed disk image awaiting notarization:', image)
    else:
        print('Release ready:', image)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--version', default='0.1.0-dev')
    parser.add_argument('--build-id', default=None)
    parser.add_argument('--sdl-source', type=Path)
    parser.add_argument('--sign-identity', help='Developer ID Application certificate name or fingerprint')
    parser.add_argument('--notary-profile', help='Keychain profile to submit the signed DMG to Apple')
    parser.add_argument('--notary-keychain', type=Path, help='Keychain file containing the notarization profile')
    parser.add_argument('--notarize-existing', metavar='DMG', type=Path,
                        help='Submit a previously signed DMG and update its checksum')
    args = parser.parse_args()
    if args.notary_keychain and not args.notary_profile:
        parser.error('--notary-keychain requires --notary-profile')
    if args.sign_identity == '-':
        parser.error('omit --sign-identity for an ad-hoc build')
    if args.notarize_existing:
        if not args.notary_profile or args.sign_identity:
            parser.error('--notarize-existing requires --notary-profile and uses the existing signature')
        image = args.notarize_existing.resolve()
        if image.suffix != '.dmg' or not image.is_file():
            parser.error('--notarize-existing requires an existing DMG file')
        finalize_image(image, signed=True, profile=args.notary_profile, keychain=args.notary_keychain)
        return
    if args.notary_profile and not args.sign_identity:
        parser.error('--notary-profile requires a Developer ID Application --sign-identity')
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
    package = [sys.executable, ROOT / 'tools/package_macos.py', '--build', runtime,
               '--sdl-prefix', sdl_prefix, '--version', args.version, '--build-id', build_id]
    if args.sign_identity:
        package += ['--sign-identity', args.sign_identity]
    run(package)
    folder = ROOT / 'dist' / ('nfs2sea-launcher-' + args.version + '-macos-arm64')
    run([sys.executable, ROOT / 'tools/audit_release.py', '--directory', folder])
    image = folder.parent / (folder.name + '.dmg')
    run([sys.executable, ROOT / 'tools/package_dmg.py', '--directory', folder,
         '--output', image, '--volume-name', 'NFS II SE Launcher ' + args.version])
    if args.sign_identity:
        run(['/usr/bin/codesign', '--sign', args.sign_identity, '--timestamp',
             '--identifier', 'io.github.eriken.nfs2sea-launcher.dmg', image])
    finalize_image(image, signed=bool(args.sign_identity), profile=args.notary_profile,
                   keychain=args.notary_keychain, manifest=folder / 'release-manifest.json')

if __name__ == '__main__':
    main()

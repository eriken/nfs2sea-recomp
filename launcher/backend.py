#!/usr/bin/env python3
"""Private disc-image import/build/launch backend; never downloads game material."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import fcntl
import hashlib
import json
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from disc_image import open_disc_image


DISC_ASSETS = {
    '.': {'nfs2sea.exe', 'eacsnd.dll', 'install.win'},
    'fedata/pc': {'art', 'audio', 'movies', 'text'},
    'gamedata': {'audio', 'carmodel', 'dashhud', 'pause', 'render', 'sim', 'tracks'},
}


def status(message):
    print('STATUS: ' + message, flush=True)


def digest(path):
    value = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            value.update(block)
    return value.hexdigest()


def find(root, name):
    matches = [p for p in root.iterdir() if p.name.casefold() == name.casefold()]
    if len(matches) != 1:
        raise RuntimeError('The selected disc does not contain ' + name + '.')
    return matches[0]


def run(command, log, env=None):
    subprocess.run([str(item) for item in command], stdout=log, stderr=subprocess.STDOUT, env=env, check=True)


def cache_valid(directory, iso_hash, build_id):
    try:
        manifest = json.loads((directory / 'installation.json').read_text())
        binary = directory / 'bin/nfs2sea'
        return (manifest['iso_sha256'] == iso_hash and manifest['build_id'] == build_id
                and binary.is_file()
                and digest(binary) == manifest['binary_sha256'])
    except (OSError, ValueError, KeyError):
        return False


def latest_legacy_game_data(installations, iso_hash):
    candidates = (data for data in installations.glob(iso_hash + '-*/GameData')
                  if (data / 'install.win').is_file())

    def last_modified(data):
        # Disc files retain their original timestamps, while game writes update them.
        return max(path.stat().st_mtime_ns for path in data.rglob('*') if path.is_file()), data.parent.name

    return max(candidates, key=last_modified, default=None)


@contextmanager
def stage_game_data(destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix='.import-', dir=destination.parent) as temporary:
        staged = Path(temporary) / 'GameData'
        yield staged
        staged.rename(destination)


def disc_asset_paths(root):
    # The original Windows game also writes into FEDATA and GAMEDATA.
    # Keep the config, save, stats, preferences, and temporary track directories local.
    for parent, names in DISC_ASSETS.items():
        directory = root
        for component in Path(parent).parts:
            directory = next((path for path in directory.iterdir()
                              if path.name.casefold() == component and path.is_dir()), None)
            if directory is None:
                break
        if directory is not None:
            for path in directory.iterdir():
                if path.name.casefold() in names:
                    yield path.relative_to(root)


def copy_disc_assets(source, assets):
    with stage_game_data(assets) as staged:
        staged.mkdir()
        for relative in disc_asset_paths(source):
            original, target = source / relative, staged / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            if original.is_dir():
                shutil.copytree(original, target)
            else:
                shutil.copy2(original, target)
        if not (staged / 'install.win').is_file():
            raise RuntimeError('The imported game assets are incomplete.')


def link_disc_assets(game_data, assets):
    # Preserve the game's original paths, including lookups by older cached builds.
    for relative in disc_asset_paths(assets):
        link = game_data / relative
        target = assets / relative
        if link.is_symlink():
            if link.resolve() != target.resolve():
                raise RuntimeError(f'Unexpected game asset link: {link}')
            continue
        link.parent.mkdir(parents=True, exist_ok=True)
        if not link.exists():
            link.symlink_to(target, target_is_directory=target.is_dir())
            continue
        # Keep the original entry intact until its replacement link is ready.
        with TemporaryDirectory(prefix='.asset-', dir=link.parent) as temporary:
            original = Path(temporary) / link.name
            link.rename(original)
            try:
                link.symlink_to(target, target_is_directory=target.is_dir())
            except OSError:
                original.rename(link)
                raise


def prepare(image, resources, cache_root, log):
    if not image.is_file():
        raise RuntimeError('Choose an existing ISO or CUE/BIN disc image, then try Launch again.')
    cache_root.mkdir(parents=True, exist_ok=True)
    with open_disc_image(image, cache_root, status) as iso:
        directory, game_data = prepare_iso(iso, resources, cache_root, log)
    try:
        remember_disc(image, json.loads((directory / 'installation.json').read_text())['iso_sha256'], cache_root)
    except (OSError, ValueError, KeyError):
        pass  # Only affects the launcher's Build/Launch label.
    return directory, game_data


DISC_INDEX = 'disc-index.json'


def disc_fingerprint(image):
    info = image.stat()
    return {'size': info.st_size, 'mtime_ns': info.st_mtime_ns}


def remember_disc(image, iso_hash, cache_root):
    """Map an unchanged image file to its disc hash, so readiness checks avoid re-reading it."""
    path = cache_root / DISC_INDEX
    try:
        index = json.loads(path.read_text())
    except (OSError, ValueError):
        index = {}
    index[str(image.resolve())] = dict(disc_fingerprint(image), sha256=iso_hash)
    temporary = path.with_name(path.name + '.tmp')
    temporary.write_text(json.dumps(index, indent=2))
    os.replace(temporary, path)


def known_disc_hash(image, cache_root):
    try:
        entry = json.loads((cache_root / DISC_INDEX).read_text())[str(image.resolve())]
        if {key: entry[key] for key in ('size', 'mtime_ns')} == disc_fingerprint(image):
            return entry['sha256']
    except (OSError, ValueError, KeyError, TypeError):
        pass
    return None


def launch_state(image, resources, cache_root, assets_root=None):
    """Report 'ready' when Launch can start the game without importing or building."""
    if not image.is_file():
        return 'build'
    build_id = json.loads((resources / 'release.json').read_text())['build_id']
    iso_hash = known_disc_hash(image, cache_root)
    if iso_hash is None and image.suffix.lower() == '.iso':
        iso_hash = digest(image)
        remember_disc(image, iso_hash, cache_root)
    if iso_hash is None:
        return 'build'  # CUE/BIN images need converting before they can be identified.
    assets = (default_assets_root() if assets_root is None else assets_root) / iso_hash / 'GameData'
    directory = cache_root / 'Installations' / (iso_hash + '-' + build_id[:12])
    return 'ready' if (assets / 'install.win').is_file() and cache_valid(directory, iso_hash, build_id) else 'build'


def prepare_iso(iso, resources, cache_root, log, *, assets_root=None):
    if not iso.is_file():
        raise RuntimeError('Choose an existing ISO file, then try Launch again.')
    configuration = json.loads((resources / 'release.json').read_text())
    build_id = configuration['build_id']
    status('Checking your disc image…')
    iso_hash = digest(iso)
    installations = cache_root / 'Installations'
    directory = installations / (iso_hash + '-' + build_id[:12])
    game_data = installations / iso_hash / 'GameData'
    if assets_root is None:
        assets_root = default_assets_root()
    assets = assets_root / iso_hash / 'GameData'
    if not game_data.exists():
        legacy = latest_legacy_game_data(installations, iso_hash)
        if legacy is not None:
            status('Bringing your existing game data and saves forward…')
            with stage_game_data(game_data) as staged:
                shutil.copytree(legacy, staged)
    if not assets.exists() and (game_data / 'install.win').is_file():
        status('Moving your imported game assets to Games…')
        copy_disc_assets(game_data, assets)
    if assets.exists():
        if not (assets / 'install.win').is_file():
            raise RuntimeError(f'Your imported game assets are incomplete: {assets}')
        link_disc_assets(game_data, assets)
    needs_build = not cache_valid(directory, iso_hash, build_id)
    if assets.is_dir() and not needs_build:
        status('Using your prepared game.')
        return directory, game_data
    directory.mkdir(parents=True, exist_ok=True)
    source = resources / 'Source'
    env = dict(os.environ)
    env['PYTHONPATH'] = str(resources / 'Python')
    env['PYTHONDONTWRITEBYTECODE'] = '1'
    status('Opening your disc image read-only…')
    mounted = subprocess.check_output(['/usr/bin/hdiutil', 'attach', '-readonly', '-nobrowse', '-plist', str(iso)], stderr=log)
    entities = plistlib.loads(mounted)['system-entities']
    mount = next((Path(entry['mount-point']) for entry in entities if entry.get('mount-point')), None)
    device = next((entry['dev-entry'] for entry in entities if entry.get('dev-entry')), None)
    try:
        if mount is None:
            raise RuntimeError('The disc image could not be mounted.')
        executable, sound = find(mount, 'NFS2SEA.EXE'), find(mount, 'EACSND.DLL')
        if digest(executable) != configuration['executable_sha256'] or digest(sound) != configuration['sound_sha256']:
            raise RuntimeError('This disc image contains an unsupported game revision. Use the supported September 1997 Need for Speed II SE disc.')
        if not assets.exists():
            status('Copying game assets to Games…')
            with TemporaryDirectory(prefix='.import-', dir=installations) as temporary:
                imported = Path(temporary) / 'GameData'
                run([sys.executable, source / 'tools/prepare_game_data.py', '--cd-root', mount,
                     '--output', imported], log, env)
                if not game_data.exists():
                    game_data.parent.mkdir(parents=True, exist_ok=True)
                    imported.rename(game_data)
                    imported = game_data
                copy_disc_assets(imported, assets)
                link_disc_assets(game_data, assets)
        if needs_build:
            prepare_build_inputs(mount, executable, sound, directory, source, log, env)
    finally:
        if device:
            subprocess.run(['/usr/bin/hdiutil', 'detach', device], stdout=log, stderr=subprocess.STDOUT)

    if not needs_build:
        return directory, game_data

    status('Building your game locally. This first launch can take a few minutes…')
    compiler = subprocess.check_output(['/usr/bin/xcrun', '--find', 'clang++'], stderr=log).decode().strip()
    generated = directory / 'generated/src/nfs2sea/disassembly'
    objects = directory / 'objects'
    objects.mkdir(exist_ok=True)
    sources = sorted(generated.glob('*.cpp')) + [source / 'src/nfs2sea/nfs2sea_main.cpp']
    flags = ['-std=c++17', '-O2', '-arch', 'arm64', '-mmacosx-version-min=15.0', '-DWITH_MMX',
             '-DGL_SILENCE_DEPRECATION', '-I' + str(source / 'include'), '-I' + str(generated),
             '-I' + str(resources / 'SDLHeaders')]
    def compile_source(item):
        index, cpp = item
        obj = objects / ('%03d.o' % index)
        run([compiler] + flags + ['-c', cpp, '-o', obj], log, env)
        return obj
    with ThreadPoolExecutor(max_workers=min(4, max(1, (os.cpu_count() or 2) // 2))) as pool:
        compiled = list(pool.map(compile_source, enumerate(sources)))
    (directory / 'bin').mkdir(exist_ok=True)
    (directory / 'Frameworks').mkdir(exist_ok=True)
    sdl = directory / 'Frameworks/libSDL3.0.dylib'
    shutil.copy2(resources.parent / 'Frameworks/libSDL3.0.dylib', sdl)
    binary = directory / 'bin/nfs2sea'
    run([compiler, '-arch', 'arm64', '-mmacosx-version-min=15.0', *compiled,
         resources / 'Runtime/libnfs_core.a', sdl, '-framework', 'OpenGL',
         '-framework', 'AppKit', '-Wl,-rpath,@executable_path/../Frameworks', '-o', binary], log, env)
    run(['/usr/bin/codesign', '--force', '--sign', '-', binary], log)
    (directory / 'installation.json').write_text(json.dumps({
        'iso_sha256': iso_hash, 'build_id': build_id, 'binary_sha256': digest(binary)
    }, indent=2) + '\n')
    return directory, game_data


def prepare_build_inputs(mount, executable, sound, directory, source, log, env):
    # Original artwork is extracted only from the user's private disc.
    icons = [item for item in mount.iterdir() if item.name.casefold() == 'nfs2sea.ico']
    if icons:
        shutil.copy2(icons[0], directory / 'Game.ico')
        try:
            run([sys.executable, source / 'tools/convert_disc_icon.py', '--ico', directory / 'Game.ico',
                 '--output', directory], log, env)
        except (OSError, subprocess.CalledProcessError) as error:
            print('Optional disc icon conversion failed: ' + str(error), file=log)
    status('Preparing the accelerated game from your disc image…')
    run([sys.executable, source / 'tools/generate.py', '--exe', executable, '--sound-dll', sound,
         '--output', directory / 'generated'], log, env)


def game_bundle(directory, resources, log):
    """Give the privately built game a macOS identity for Dock/app switching."""
    app = directory / 'Need for Speed II SE.app'
    contents = app / 'Contents'
    info = {'CFBundleName': 'Need for Speed II SE', 'CFBundleDisplayName': 'Need for Speed II SE',
            'CFBundleIdentifier': 'io.github.eriken.nfs2sea-game', 'CFBundleExecutable': 'nfs2sea',
            'CFBundlePackageType': 'APPL', 'CFBundleVersion': '1', 'LSMinimumSystemVersion': '15.0',
            'NSHighResolutionCapable': True, 'CFBundleIconFile': 'Game.icns'}
    files = [(directory / 'bin/nfs2sea', contents / 'MacOS/nfs2sea'),
             (directory / 'Frameworks/libSDL3.0.dylib', contents / 'Frameworks/libSDL3.0.dylib'),
             (resources / 'Launcher.icns', contents / 'Resources/Game.icns')]
    plist = contents / 'Info.plist'
    data = plistlib.dumps(info)
    inputs = {str(destination.relative_to(app)): digest(source) for source, destination in files}
    inputs['Contents/Info.plist'] = hashlib.sha256(data).hexdigest()
    stamp = directory / 'game-bundle.json'
    try:
        cached = json.loads(stamp.read_text())
        actual = {str(path.relative_to(app)): digest(path) for path in app.rglob('*') if path.is_file()}
        if cached['inputs'] == inputs and cached['outputs'] == actual and actual:
            return contents / 'MacOS/nfs2sea'
    except (OSError, ValueError, KeyError):
        pass
    for source, destination in files:
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, destination)
    plist.write_bytes(data)
    run(['/usr/bin/codesign', '--force', '--sign', '-', app], log)
    # Signing can change the copied executable's bytes. Record signed outputs
    # separately from their source hashes so later launches reuse a valid bundle.
    outputs = {str(path.relative_to(app)): digest(path) for path in app.rglob('*') if path.is_file()}
    stamp.write_text(json.dumps({'inputs': inputs, 'outputs': outputs}, indent=2) + '\n')
    return contents / 'MacOS/nfs2sea'


def reset_tournament_progress(game_data):
    """Reset our versioned Tournament records, retaining race preferences."""
    settings_size = 0x56 + 4 + 0xb2
    tournament_end = settings_size + 1 + 8 + 0x2c8
    payload_size = tournament_end + 1 + 0x12 + 9
    updates = {}
    for name in ('session-tournament.dat', 'session-state.dat'):
        path = game_data / name
        if not path.exists():
            continue
        if path.stat().st_size != 12 + payload_size:
            raise RuntimeError('Saved race data is damaged. Tournament progress was not reset.')
        record = path.read_bytes()
        payload = bytearray(record[12:])
        def checksum(data):
            value = 2166136261
            for byte in data:
                value = ((value ^ byte) * 16777619) & 0xffffffff
            return value
        if (record[:8] != b'NFS2SES\x01' or
                int.from_bytes(record[8:12], 'little') != checksum(payload) or
                payload[5] != 0 or payload[6] > 2 or
                payload[settings_size] > 1 or payload[tournament_end] > 2 or
                (payload[settings_size] and payload[6] != 1) or
                (payload[tournament_end] and payload[6] != 2)):
            raise RuntimeError('Saved race data is damaged. Tournament progress was not reset.')
        if payload[6] != 1:
            continue
        payload[12] = 0  # First track; native setup refreshes its cached record.
        payload[16:20] = bytes(4)
        payload[settings_size:tournament_end] = bytes(tournament_end - settings_size)
        updates[path] = record[:8] + checksum(payload).to_bytes(4, 'little') + payload
    # Validate every record and stage all writes before replacing any save.
    if updates:
        with TemporaryDirectory(prefix='.reset-tournament-', dir=game_data) as temporary:
            for path, data in updates.items():
                (Path(temporary) / path.name).write_bytes(data)
            for path in updates:
                os.replace(Path(temporary) / path.name, path)
    return bool(updates)


def reset_selected_tournament(image, cache_root):
    if not image.is_file():
        raise RuntimeError('Choose your game disc image before resetting Tournament progress.')
    with open_disc_image(image, cache_root, status) as iso:
        iso_hash = digest(iso)
        installations = cache_root / 'Installations'
        data = installations / iso_hash / 'GameData'
        if not data.is_dir():
            data = latest_legacy_game_data(installations, iso_hash)
        if data is None:
            return False
        return reset_tournament_progress(data)


def default_assets_root():
    return Path.home() / 'Games' / 'NFS2SEA'


def remove_game_files(assets_root=None):
    """Delete imported disc assets; saves and settings in Application Support stay.

    The next launch imports the assets again from the disc image, and the
    existing GameData links resolve to the recreated files.
    """
    assets_root = default_assets_root() if assets_root is None else assets_root
    parent = assets_root.parent
    if assets_root.is_symlink():
        raise RuntimeError(f'{assets_root} links to another location. Remove it in Finder instead.')
    # An interrupted removal leaves a hidden folder behind; finish it as well.
    pending = sorted(parent.glob('.' + assets_root.name + '-removing-*')) if parent.is_dir() else []
    if not assets_root.exists() and not pending:
        return False
    if assets_root.exists():
        # Move first, so an interrupted delete never leaves partial assets in place.
        staged = parent / f'.{assets_root.name}-removing-{os.getpid()}'
        assets_root.rename(staged)
        pending.append(staged)
    for path in pending:
        shutil.rmtree(path)
    try:
        parent.rmdir()  # Only succeeds when ~/Games is now empty.
    except OSError:
        pass
    return True


def video_environment(video_mode=None, render_scale=1, fullscreen=False):
    """Translate launcher modes, retaining the existing CLI scaling flags."""
    native = video_mode == 'native'
    if video_mode is not None:
        render_scale = {'original': 1, 'enhance': 2, 'enhance-2x': 3, 'native': 3}[video_mode]
        fullscreen = native
    env = dict(os.environ, NFS2SEA_RENDER_SCALE=str(render_scale),
               NFS2SEA_FULLSCREEN='1' if fullscreen else '0',
               NFS2SEA_NATIVE_RESOLUTION='1' if native else '0')
    env.pop('NFS2SEA_WINDOW_HEIGHT_PERCENT', None)
    if not fullscreen:
        env['NFS2SEA_WINDOW_HEIGHT_PERCENT'] = ('55', '70', '85')[render_scale-1]
    return env


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--image', '--iso', dest='image', type=Path)
    parser.add_argument('--resources', type=Path)
    parser.add_argument('--cache-root', required=True, type=Path)
    parser.add_argument('--video-mode', choices=('original', 'enhance', 'enhance-2x', 'native'))
    parser.add_argument('--render-scale', type=int, choices=(1,2,3), default=1)
    parser.add_argument('--fullscreen', action='store_true')
    parser.add_argument('--widescreen', action='store_true')
    parser.add_argument('--disable-idle-demo', action='store_true')
    parser.add_argument('--skip-intro', action='store_true')
    parser.add_argument('--prepare-only', action='store_true')
    parser.add_argument('--reset-tournament', action='store_true')
    parser.add_argument('--remove-game-files', action='store_true')
    parser.add_argument('--check', action='store_true',
                        help='report whether Launch needs to import or build first; leaves game data untouched')
    args = parser.parse_args()
    if not args.remove_game_files and (args.image is None or args.resources is None):
        parser.error('--image and --resources are required')
    if args.check:
        # Read-only and lock-free, so it also works while the game is running.
        args.cache_root.mkdir(parents=True, exist_ok=True)
        try:
            state = launch_state(args.image.resolve(), args.resources.resolve(), args.cache_root.resolve())
        except Exception:
            state = 'build'
        print('STATE: ' + state, flush=True)
        return 0
    args.cache_root.mkdir(parents=True, exist_ok=True)
    log_path = args.cache_root / 'launcher.log'
    with (args.cache_root / 'launcher.lock').open('a') as lock, log_path.open('a') as log:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            print('ERROR: The game is already running or being prepared. Close it before trying again.', flush=True)
            return 1
        log.truncate(0)
        try:
            if args.remove_game_files:
                removed = remove_game_files()
                status('Game files removed. They are imported again from your disc image the next time you launch.'
                       if removed else 'No imported game files were found.')
                return 0
            if args.reset_tournament:
                changed = reset_selected_tournament(args.image.resolve(), args.cache_root.resolve())
                status('Tournament progress reset. Your next Tournament starts from the first track.' if changed
                       else 'No saved Tournament progress was found.')
                return 0
            directory, game_data = prepare(args.image.resolve(), args.resources.resolve(), args.cache_root.resolve(), log)
            if args.prepare_only:
                status('Your game is ready.')
                return 0
            icon = directory / 'Game.png'
            if icon.is_file():
                print('ICON: ' + str(icon), flush=True)
            status('Running Need for Speed II SE…')
            game_env = video_environment(args.video_mode, args.render_scale, args.fullscreen)
            release = json.loads((args.resources / 'release.json').read_text())
            game_env['NFS2SEA_VERSION'] = release['version']
            game_env['NFS2SEA_WIDESCREEN'] = '1' if args.widescreen else '0'
            game_env['NFS2SEA_DISABLE_IDLE_DEMO'] = '1' if args.disable_idle_demo else '0'
            game_env['NFS2SEA_SKIP_INTRO'] = '1' if args.skip_intro else '0'
            game_env['NFS2SEA_ICON'] = str(directory / 'Game.bmp') if (directory / 'Game.bmp').is_file() else str(args.resources.resolve() / 'Launcher.bmp')
            executable = game_bundle(directory, args.resources.resolve(), log)
            result = subprocess.run([str(executable), str(game_data)], stdout=log, stderr=subprocess.STDOUT,
                                    env=game_env, pass_fds=(lock.fileno(),))
            if result.returncode:
                raise RuntimeError('The game quit unexpectedly. Open the log for details.')
            status('Ready to launch again.')
            return 0
        except Exception as error:
            message = 'Game preparation failed. Open the log for details.' if isinstance(error, subprocess.CalledProcessError) else str(error)
            print('ERROR: ' + message, flush=True)
            print(repr(error), file=log)
            return 1

if __name__ == '__main__':
    raise SystemExit(main())

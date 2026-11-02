# nfs2sea-recomp

Experimental native ARM64 macOS port of **Need for Speed II: Special Edition's
3dfx-accelerated executable (`NFS2SEA.EXE`)**. Glide 2 calls are translated to
OpenGL on the Apple GPU. No Windows, Wine, or Rosetta is used.

This repository contains the runtime, translator, and build tools. **Bring your
own ISO.** Game graphics, audio, original executables/DLLs, disc images, and
generated game translations stay on the user's machine. Only the accelerated
version is targeted; the separate software-rendered game and NFS III are absent.

Based on [motor-dev/nfs-recompiled](https://github.com/motor-dev/nfs-recompiled).
See [THIRD_PARTY.md](THIRD_PARTY.md) for provenance and source notices.

## Status

Tested on an Apple M3 Pro: intro/menu, race loading and play, pause/resume, and
Quit to System. This is an experimental port. Intro/menu transition pacing needs
refinement; the inherited backend does not implement every Glide effect. Fog
utilities are present, but fog is not yet applied to rendered pixels. All tracks,
long sessions, controllers, multiplayer, and other macOS versions are unverified.
Floating point uses double precision rather than exact x87 80-bit arithmetic.

## Build from your own disc

Requires an Apple Silicon Mac, Apple's command-line developer tools, Python
3.9+, CMake, SDL3, and the supported SE disc revision. The address map currently
requires these SHA-256 hashes; the generator rejects other revisions explicitly:

| Input | SHA-256 |
|---|---|
| `NFS2SEA.EXE` | `1155f0a49058509184584667ee7389803cacec024d00fce8be972b619c8574b0` |
| `EACSND.DLL` | `1847ad1970f6959f4cc406dc0f755b6d096a0bada4954a6e2da9a34543943e64` |

```sh
brew install cmake sdl3
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
```

Mount your ISO read-only (or use an already extracted disc directory):

```sh
hdiutil attach -readonly -nobrowse '/path/to/Need for Speed II SE.iso'
```

Generate the executable translation locally and prepare writable runtime files:

```sh
.venv/bin/python tools/generate.py --exe /Volumes/NFSIISE/NFS2SEA.EXE --sound-dll /Volumes/NFSIISE/EACSND.DLL
.venv/bin/python tools/prepare_game_data.py --cd-root /Volumes/NFSIISE --output local/GameData
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build --parallel 6
./build/nfs2sea "$PWD/local/GameData"
```

Substitute your actual mount path if macOS chooses a different name.
`prepare_game_data.py` refuses to overwrite an existing directory to protect saves.
It copies the accelerated executable as the game's local disc marker. Your ISO
can be unmounted once the local files have been prepared.

## Repository boundaries

- Tracked: compatibility runtime, accelerated entry point, translator, source
  notices, tests, and build instructions.
- Ignored: `generated/`, `local/`, builds, discs, game binaries, graphics/audio,
  packaged apps, and archives.
- `generated/` contains game-derived C++ and executable segment arrays. It is
  intentionally not committed, even though its files have source extensions.

Run `python3 tools/check_source_only.py` after staging changes. It audits the
actual Git index and rejects media/binaries, generated translations, and embedded
executable segments. CI repeats this check. No game files are used by public CI.

The local generation/import steps can be invoked by a future ISO-based launcher.
The repository currently provides command-line tooling rather than a launcher UI.

## Tests without game files

```sh
python3 -m unittest discover -s tests -p 'test_*.py'
cmake -S . -B build-runtime -DBUILD_GAME=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-runtime --parallel 6
ctest --test-dir build-runtime --output-on-failure
```

The shutdown regression keeps the macOS event pump alive until worker-local
resource destructors complete their main-thread callbacks. Source-workflow tests
check asset rejection and preservation of existing saves during data preparation.

# nfs2sea-recomp

Experimental native ARM64 macOS port of **Need for Speed II: Special Edition's
3dfx-accelerated executable (`NFS2SEA.EXE`)**. Glide 2 calls are translated to
OpenGL on the Apple GPU. No Windows, Wine, or Rosetta is used.

This repository contains the runtime, translator, and build tools. **Bring your
own ISO or CUE/BIN image.** Game graphics, audio, original executables/DLLs, disc images, and
generated game translations stay on the user's machine. Only the accelerated
version is targeted; the separate software-rendered game and NFS III are absent.

Based on [motor-dev/nfs-recompiled](https://github.com/motor-dev/nfs-recompiled).
See [THIRD_PARTY.md](THIRD_PARTY.md) for provenance and source notices.

## macOS launcher

Download the Apple Silicon launcher from [Releases](https://github.com/eriken/nfs2sea-recomp/releases).
Open the DMG and drag **NFS II SE Launcher.app** to **Applications**, then eject the disk image.
Open the installed app, choose your ISO or CUE file in the dialog, then press **Launch**. First launch
prepares and compiles your private game component; later launches reuse it.
Requires macOS 15 or later and Apple's Command Line Tools. The app offers the
Apple installer if needed; Homebrew is not required. The launcher
is ad-hoc signed and is not notarized.

For CUE/BIN dumps, select the `.cue` file and keep the referenced BIN files beside
it (relative subfolders are supported). Selecting a `.bin` also works when a CUE
with the same basename is beside it. The launcher reads the data track into a
private temporary ISO and removes it after preparation; original images are
unchanged. MODE1/2048, MODE1/2352 and MODE2 Form 1 tracks (2048, 2336 or 2352-byte
sectors) are supported, including data followed by audio in a shared 2352-byte
BIN or separate track files. Multiple data tracks and MODE2 Form 2 are rejected.
Audio tracks are not imported; the port uses the game's audio files on the data
track. The supported game revision is unchanged.

Choose **Original**, **Enhance**, **Enhance 2x**, or **Native** under
**Video modes** in the launcher. Original uses the original rendering resolution;
Enhance and Enhance 2x retain the previous 2× and 3× rendering levels and open in
progressively larger windows (55%, 70%, and 85% of the usable display height).
Native opens fullscreen and renders at the display drawable's pixel resolution,
including Retina pixels, rather than a fixed multiple of 640×480. The standard
4:3 view fits inside the display; widescreen races use the full drawable.
All four modes include 4× MSAA, with a single-sample fallback if unavailable.
Textured draws use hardware bilinear filtering; mipmapped draws use trilinear
filtering and up to 8× anisotropic filtering when the driver supports it. Original
mip levels are retained, with missing smaller levels generated from resolved
colours. Palette changes remain ordered with queued draws. Distance fog follows
the game's Glide fog settings. Original textures and menu artwork retain their
original detail. Settings apply on the next launch without rebuilding the game. Existing fullscreen preferences
migrate to Native; existing windowed settings retain their rendering level.
Press **Option–Return** during play to switch between fullscreen and windowed
presentation. Render resolution and race aspect ratio are chosen at launch.
Enable **Widescreen races** for a wider horizontal race view with the original
camera scale and proportions. The HUD, mirror, and map adapt to the wider view;
menus and loading artwork retain their original 4:3 layout. The race aspect
ratio is chosen from the window at launch. Arbitrary live aspect-ratio changes,
other displays, ultrawide setups, and split-screen remain unverified.

Fullscreen uses a borderless window on the current desktop so app switching
returns to the game. Its menu bar and Dock hide while the game is active;
Option–Return still toggles modes. Selecting the launcher while playing
brings the game forward.

The launcher extracts the original icon from your ISO for its header and for both
running apps’ Dock icons. The download and Finder use an independently drawn
fallback icon; original game artwork stays in your private library.

Game files and saves stay in `~/Library/Application Support/NFS2SEA`.
The release contains only the launcher, translator, runtime and supporting libraries.
The privately compiled game is placed in a local macOS app bundle for Dock and
app-switching integration; it is not included in the download.

Tournament follows the existing track order automatically, skipping completed
tracks and hiding the Location selector in both single-player and multiplayer.
Multiplayer Tournament progress lasts only for the current session and does not
load or overwrite offline saves. Use **Reset Tournament Progress…** in
the launcher to restart from the first track with cleared standings. The reset
keeps your car and opponent setup and leaves Single Race and Knockout progress
unchanged. Close the game before resetting; the action applies to the selected
disc and does not launch or rebuild the game.

Offline race setup is remembered between sessions: race mode, track, car, and
opponents return on the main menu. Tournament standings and knockout progress
are saved when leaving the race/results menus. An interrupted race starts again
from the beginning. Each mode keeps its own setup and event progress: switching
to Single Race suspends a Tournament or Knockout, and switching back resumes it,
even after restarting the game. A mode with no saved session keeps your current
car; Single Race and Knockout also keep the current location. Tournament selects
its location from the unfinished tracks. Saved sessions restore their car and
opponent settings.

The launcher hides while the game runs and returns when it closes. Exit to System
uses the original in-game Yes/No confirmation, controlled with the stick and A
or the keyboard.

## Status

Tested on an Apple M3 Pro: intro/menu, race loading and play, pause/resume, and
Quit to System. This is an experimental port. Intro/menu transition pacing needs
refinement. Tab is the original screenshot key; screenshot capture is unsupported
and the key is ignored safely.
The backend does not implement every Glide effect. Table-based and iterated-alpha
fog are applied after colour combining, preserving transparency and alpha tests.
All tracks, long sessions, controllers, multiplayer, and other macOS versions are
unverified.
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

## Release builds

GitHub Actions checks source boundaries and builds the ARM64 launcher on macOS 15.
Tags matching `v*` publish a regular GitHub release with a compressed DMG and SHA-256 checksum.
No game files or generated game translation enter CI. Both the package directory
and the contents of the final DMG are audited before upload. The DMG includes an
Applications shortcut for installing the launcher.

To reproduce locally, install CMake and the Python requirements, then run:

```sh
.venv/bin/python tools/build_macos_release.py --version 0.1.0-dev
```

SDL is built from a pinned source revision. The package targets macOS 15 ARM64.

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

The local graphics regression uses generated red/blue textures to verify that
queued triangles retain their texture pixels when the same texture address is
reused before a frame swap. It also checks late palette updates, clipped mirror
clears and drawing, staged CPU backgrounds, separate front/back buffers, and
overlapping surfaces in W-depth and Z-depth modes. Texture-edge checks also verify
clamping at Original, 2×, and 3×, while preserving requested wrapping. Filtering
and fog checks cover bilinear weights, point sampling, supplied and generated
mipmaps, trilinear selection, anisotropic sampler state, palette updates, fog
table interpolation and mode changes at 1×, 2×, 3× and Native resolution. It requires a graphical macOS session, and is also
run by the macOS release pipeline:

```sh
cmake -S . -B build-runtime -DBUILD_GAME=OFF -DBUILD_GRAPHICS_TESTS=ON
cmake --build build-runtime --parallel 4
ctest --test-dir build-runtime --output-on-failure
```

W-buffer draws use `GrVertex.oow`; Z-buffer draws use `GrVertex.ooz`, as specified
in the [original Glide 2.2 Programming Guide](https://www.gamers.org/dEngine/xf3D/glide/glidepgm.htm).
The host depth attachment uses 24-bit precision to keep nearby car panels ordered.

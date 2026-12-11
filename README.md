# Need for Speed II SE for Mac

Play **Need for Speed II: Special Edition** on an Apple Silicon Mac without
Windows, Wine, or Rosetta. This is an experimental community port of the game's
3dfx version, with sharper rendering, widescreen races and controller support.

**You'll need your own game disc image.** The download includes no game files.

<p align="center">
  <img src="docs/images/launcher.webp" alt="The NFS II SE launcher with display and startup options" width="56%">
  <img src="docs/images/race.webp" alt="A widescreen race in the macOS port, running in a window" width="41.5%">
</p>

## Get started

You need an **Apple Silicon Mac**, **macOS 15 or later**, and a Windows
**Special Edition** disc image in ISO or CUE/BIN format. Only one disc revision
is currently supported; the launcher checks it before preparing the game.

1. Download the launcher DMG from [Releases](https://github.com/eriken/nfs2sea-recomp/releases).
2. Open it, drag **NFS II SE Launcher.app** into **Applications**, then eject the disk image.
3. Open the launcher, choose your disc image, and press **Launch**.

For CUE/BIN images, choose the `.cue` file and keep its BIN files alongside it.
Your original disc image is left unchanged.

The first launch prepares the game and can take a few minutes. If Apple's
Command Line Tools are missing, the launcher offers to open their installer.
Later launches reuse the prepared game. Homebrew isn't needed.

Release builds are signed with Developer ID and notarized by Apple.

## Video options

Choose a video mode in the launcher:

- **Original** keeps the game's original rendering resolution.
- **Enhance** and **Enhance 2x** offer sharper rendering in larger windows.
- **Native** opens fullscreen at your display's resolution, including Retina detail.

All modes smooth polygon edges and improve texture filtering. The original
textures and menu artwork keep their original level of detail.

Enable **Widescreen races** for a wider view without stretching the cars or
scenery. Menus keep their original 4:3 layout. Video settings apply next launch;
press **Option–Return** during play to switch between fullscreen and windowed mode.

You can switch back to the launcher while playing, then choose **Return to Game**
to resume. The launcher also has options to skip the intro and disable the idle menu demo.
Press **Tab** to save a PNG screenshot in **Pictures → NFS II SE**. Captures use
your selected render resolution and brightness, including widescreen races.

## Saves and progress

Imported game assets live in `~/Games/NFS2SEA`.
Saves and in-game settings stay in `~/Library/Application Support/NFS2SEA`.
The launcher moves assets from an existing installation the next time you launch it.
Your offline race setup, Tournament standings and Knockout progress are remembered
between sessions. Each race mode keeps its own progress; an interrupted race
starts again from the beginning.

To restart a Tournament, close the game and choose **Reset Tournament Progress…**
in the launcher. This keeps your car and opponent setup and leaves the other
race modes alone. Multiplayer Tournament progress lasts for that session only.

To free up disk space, close the game and choose **Remove Game Files…** in the
launcher. This deletes the files imported into `~/Games/NFS2SEA` but keeps your
saves and settings. They're imported again from your disc image next time you launch.

## For developers

See the [developer guide](docs/development.md) for building from your own disc,
supported file hashes, tests and release packaging. Contributions for the macOS
build are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md).

Based on [motor-dev/nfs-recompiled](https://github.com/motor-dev/nfs-recompiled).
See [THIRD_PARTY.md](THIRD_PARTY.md) for credits and source notices. The source
code is available under the BSD 3-Clause License; see [LICENSE](LICENSE).

## Disclaimer

This is an unofficial fan project. It is not affiliated with, endorsed by or
sponsored by Electronic Arts Inc. Need for Speed is a trademark of Electronic
Arts Inc.; other trademarks belong to their respective owners. No game files are
included or distributed — you need your own legally obtained copy of the game.
The software is provided as is, without warranty of any kind.

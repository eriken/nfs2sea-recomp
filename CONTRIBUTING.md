# Contributing

Thanks for your interest in the project! Bug reports and pull requests are
welcome as long as they fit the project's scope.

## Scope

This project is a native **macOS port for Apple Silicon** of the 3dfx version
of *Need for Speed II: Special Edition* (`NFS2SEA.EXE`).

Pull requests are accepted for:

- bug fixes and improvements to the macOS build, launcher and packaging
- rendering, input, audio and compatibility fixes for the game on macOS
- tests, documentation and build tooling that support the macOS build

Out of scope:

- **Windows or Linux support.** If you want the game on another platform,
  please fork the project; the BSD 3-Clause license allows it. The upstream
  [motor-dev/nfs-recompiled](https://github.com/motor-dev/nfs-recompiled)
  project may also be a better starting point.
- Intel Macs, the software-rendered executable, other disc revisions, and other
  Need for Speed games.

If you're unsure whether something fits, open an issue before starting work.

## Game files

Never include game files in issues, pull requests or commits. That covers disc
images, executables, DLLs, extracted graphics, audio or video, and the
translated code in `generated/`. Don't link to downloads of the game either.
Issues or pull requests containing game material will be removed.

## Reporting bugs

Please include:

- your Mac model and macOS version
- the launcher version (shown in the window title)
- your video mode and widescreen setting
- steps to reproduce, and what you expected to happen
- any crash report from Console.app, if the game crashed

## Pull requests

1. Keep each pull request focused on one change.
2. Add or update a test where practical: a Python test in `tests/test_*.py`, or a
   C++ runtime or graphics test registered in `CMakeLists.txt`.
3. Run the checks described in the [developer guide](docs/development.md):

   ```sh
   python3 -m unittest discover -s tests -p 'test_*.py'
   cmake -S . -B build-runtime -DBUILD_GAME=OFF -DBUILD_GRAPHICS_TESTS=ON -DCMAKE_BUILD_TYPE=Release
   cmake --build build-runtime --parallel 6
   ctest --test-dir build-runtime --output-on-failure
   python3 tools/check_source_only.py
   ```

4. Describe what you changed and how you tested it, ideally in the game itself.
   Mention which Mac you tested on.

Leave version numbers and `docs/release-notes.md` alone; the maintainer handles
releases.

## License

By contributing, you agree that your contributions are licensed under the
project's [BSD 3-Clause License](LICENSE).

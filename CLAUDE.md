# CLAUDE.md

Native ARM64 macOS port of the 3dfx build of *Need for Speed II: Special Edition*
(`NFS2SEA.EXE`), based on motor-dev/nfs-recompiled. The x86 executable is
statically translated to C++ (`tools/generate.py`, Capstone), linked against a
compatibility runtime (Win32/DirectX/DirectInput shims on SDL3, Glide 2 → OpenGL),
and shipped as a Swift launcher app that imports the user's own disc image.

Player docs: `README.md`. Developer docs: `docs/development.md` (build, hashes,
tests, signing/notarization). Changelog: `docs/release-notes.md`.

## Layout

- `src/lib/` – runtime: Glide renderer/TMU, Win32 + DirectX shims (`winapi/`),
  SDL backend (`sdl-backend/`: input, mouse, gamepad), widescreen, screenshots,
  game sessions. `src/nfs2sea/nfs2sea_main.cpp` – entry point.
- `include/` – CPU/FPU/MMX emulation headers, `sse2neon.h`, winapi headers.
- `tools/generate.py` – translator and game-specific hooks; `prepare_game_data.py`
  – extracts writable runtime files; `build_macos_release.py`,
  `package_*.py`, `audit_release.py` – release packaging; `release_notes.py`;
  `check_source_only.py` – Git index audit.
- `launcher/` – `Launcher.swift` (UI), `backend.py`, `disc_image.py` (ISO/CUE/BIN import).
- `disasm/` – disassembly helpers used by the generator.
- `tests/` – Python `test_*.py` (no game files) and C++ runtime/graphics tests built via CMake.
- Ignored, local-only: `generated/`, `local/`, `build*/`, `dist/`, `.venv/`.
  Disc images are kept outside the repo; see `CLAUDE.local.md` if present.

## Hard rules

- **Never commit game-derived content**: no disc data, EXE/DLL bytes, media,
  `generated/` translations or embedded segment arrays. Run
  `python3 tools/check_source_only.py` after staging; CI repeats it. The only
  exception is README screenshots: small WebP/PNG files directly in `docs/images/`.
- Only one disc revision is supported (SHA-256 hashes in `docs/development.md`);
  the generator must keep rejecting others explicitly.
- Don't publish personal info: commits use the maintainer's GitHub noreply
  address, and machine-specific paths belong in the untracked `CLAUDE.local.md`.

## Build and test

```sh
.venv/bin/python -m pip install -r requirements.txt
python3 -m unittest discover -s tests -p 'test_*.py'
cmake -S . -B build-runtime -DBUILD_GAME=OFF -DBUILD_GRAPHICS_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-runtime --parallel 6
ctest --test-dir build-runtime --output-on-failure
```

Full game build (needs mounted disc, see `docs/development.md`): `tools/generate.py`
→ `tools/prepare_game_data.py` → `cmake -S . -B build` → `./build/nfs2sea local/GameData`.
Local launcher package: `.venv/bin/python tools/build_macos_release.py --version <ver>`
(outputs to `dist/`). "Launch the latest launcher" means opening the newest
`NFS II SE Launcher.app` in `dist/`.

## Release workflow

- Each user-facing change ships as a patch version (`v0.3.N`). The commit
  subject names it, e.g. "Enable in-game menu mouse support for v0.3.25", and the
  same commit adds `## Changes in 0.3.N` at the top of `docs/release-notes.md`.
- Release notes are short, player-facing bullets about that version only.
  `tools/release_notes.py` extracts the section for the GitHub release body
  (the "Changes in" heading is stripped). Releases are titled by date
  ("NFS II SE Launcher YYYY-MM-DD").
- Pushing a `v*` tag triggers `.github/workflows/macos-release.yml`: source audit,
  tests, ARM64 build, Developer ID signing, notarization, stapling, DMG audit,
  checksum, GitHub release. Confirm with the user before tagging or pushing.
- Add a regression test (Python hook test or C++/graphics test) with each fix.

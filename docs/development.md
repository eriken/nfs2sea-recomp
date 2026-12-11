# Developer guide

For installation and game settings, see the [README](../README.md).

This is a native ARM64 port of the 3dfx-accelerated `NFS2SEA.EXE`. Glide 2 calls
are translated to OpenGL. The separate software-rendered executable and NFS III
are outside the scope of this project. Floating point uses double precision
rather than exact x87 80-bit arithmetic.

## Build from your own disc

Requires an Apple Silicon Mac, Apple's command-line developer tools, Python
3.9+, CMake, SDL3 3.4+, and the supported SE disc revision. The address map currently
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
The only images it accepts are README screenshots: WebP or PNG files of at most
512 KB placed directly in `docs/images/`.

## Release builds

GitHub Actions checks source boundaries and builds the ARM64 launcher on macOS 15.
Tags matching `v*` publish a GitHub release once the Developer ID–signed DMG
passes Apple's notarization and the stapled ticket validates. The workflow writes
the SHA-256 checksum after stapling and checks it again before publishing. Branch
and pull request builds use ad-hoc signing and require no Apple credentials.

No game files or generated game translation enter CI. The workflow audits the
package directory and verifies the mounted DMG against the build manifest.
The DMG contains the launcher and an Applications shortcut.

### GitHub Actions setup

In **Settings → Secrets and variables → Actions**, add these repository secrets
before pushing a release tag.

| Secret | Value |
| --- | --- |
| `MACOS_CERTIFICATE_P12_BASE64` | Base64 of a password-protected `.p12` export containing one Developer ID Application certificate and its private key |
| `MACOS_CERTIFICATE_PASSWORD` | Password used for that export |
| `APPLE_NOTARY_KEY_P8_BASE64` | Base64 of the App Store Connect team API key's `.p8` file |
| `APPLE_NOTARY_KEY_ID` | Key ID shown in App Store Connect |
| `APPLE_NOTARY_ISSUER_ID` | Issuer ID shown in App Store Connect |

Export the signing identity from Keychain Access and generate a team API key in
App Store Connect under **Users and Access → Integrations → App Store Connect
API**. Encode the `.p12` and `.p8` files with `base64 -i /path/to/file` when
setting the two Base64 secrets. The runner imports the credentials into a
temporary keychain and deletes it after the build.

### Local builds

To reproduce locally, install CMake and the Python requirements, then run:

```sh
.venv/bin/python tools/build_macos_release.py --version 0.1.0-dev
```

SDL is built from a pinned source revision. The package targets macOS 15 ARM64.

For a Developer ID release, install a Developer ID Application certificate and
its private key in Keychain, then create a notarization profile once. The command
prompts for the App Store Connect credentials and saves them in Keychain.

```sh
xcrun notarytool store-credentials nfs2sea-notary
security find-identity -v -p codesigning
.venv/bin/python tools/build_macos_release.py --version v0.3.25 \
  --sign-identity 'Developer ID Application: NAME (TEAMID)' \
  --notary-profile nfs2sea-notary
```

The builder signs the launcher and its libraries with hardened runtime and
secure timestamps, signs the DMG, and waits for Apple to accept it. It staples
and validates the ticket after auditing the image, then writes its SHA-256
checksum. Omitting `--notary-profile` creates a signed DMG awaiting notarization.
To submit that DMG later or retry an interrupted submission, use the existing
image without rebuilding:

```sh
.venv/bin/python tools/build_macos_release.py --notary-profile nfs2sea-notary \
  --notarize-existing dist/nfs2sea-launcher-v0.3.25-macos-arm64.dmg
```

## Tests without game files

```sh
python3 -m unittest discover -s tests -p 'test_*.py'
cmake -S . -B build-runtime -DBUILD_GAME=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-runtime --parallel 6
ctest --test-dir build-runtime --output-on-failure
```

Graphics tests require a graphical macOS session. They cover texture filtering,
fog, transparency, palette and upload ordering, depth, mirror clipping, MSAA,
brightness, screenshot capture, and Native-resolution rendering. They also run in the release pipeline:

```sh
cmake -S . -B build-runtime -DBUILD_GAME=OFF -DBUILD_GRAPHICS_TESTS=ON
cmake --build build-runtime --parallel 4
ctest --test-dir build-runtime --output-on-failure
```

W-buffer draws use `GrVertex.oow`; Z-buffer draws use `GrVertex.ooz`, as specified
in the [original Glide 2.2 Programming Guide](https://www.gamers.org/dEngine/xf3D/glide/glidepgm.htm).
The host depth attachment uses 24-bit precision to keep nearby car panels ordered.

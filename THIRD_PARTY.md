# Provenance and third-party notices

The translator and compatibility runtime originate in
[motor-dev/nfs-recompiled](https://github.com/motor-dev/nfs-recompiled), pinned
at commit `77ebdb3b6a21925ccfc4fc4c1d712abec3e1945a`. This repository carries
local macOS ARM64 and NFS II SE 3dfx adaptations. Its initial history is a clean
source-only import: upstream binary and game-derived files were excluded.
The upstream checkout does not include a LICENSE file. Its author, TryCatch2022,
stated publicly that the project is open source under the modified BSD license
and may be forked and improved
([motor-dev/nfs-recompiled#1](https://github.com/motor-dev/nfs-recompiled/issues/1#issuecomment-4923036440),
2026-07-09; [archived copy](https://web.archive.org/web/20261202064557/https://github.com/motor-dev/nfs-recompiled/issues/1)). The upstream-derived code and this repository's changes are
distributed under the BSD 3-Clause License in [LICENSE](LICENSE). Bundled
third-party files listed below keep their own licenses and notices.

- `include/sse2neon.h`: SSE2NEON v1.8.0, MIT license and copyright notice in file.
  Source: https://github.com/DLTcollab/sse2neon/tree/v1.8.0
- `disasm/pefile.py` and ordinal lookup data: bundled upstream PE reader,
  version 2018.8.8, preserving Ero Carrera's original copyright notice.
  Project: https://github.com/erocarrera/pefile
- Capstone is installed separately, pinned in `requirements.txt`.
  Project: https://github.com/capstone-engine/capstone
- SDL3 and OpenGL are linked dependencies, not bundled binaries in this repository.
  SDL3 licensing: https://github.com/libsdl-org/SDL/blob/main/LICENSE.txt

Need for Speed II SE and its original executable, sound, graphics, disc data,
and other game material are not licensed by this repository. They are supplied
locally by the user and are excluded from this repository, along with the
machine-generated executable translation.

The original `NFS2SEA.ICO` is extracted from the user’s disc into the private
installation cache for running-app icons. It is not included in source or release
packages. The packaged fallback icon is drawn by `launcher/MakeIcon.swift` and
contains no copied game artwork.

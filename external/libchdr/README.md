# libchdr

Romain Tisserand's libchdr (https://github.com/rtissera/libchdr, master at 72db197, 2026-11-28): a reader for MAME's
CHD format. BSD-3-Clause (`LICENSE.txt`, also `licenses/libchdr-BSD-3-Clause.txt`). Vitrine reads CD images in CHD
with it (`src/devices/storage/optical/cd_image`).

Kept: `src/` (less the micro-flac backend), `include/libchdr`, `include/dr_libs/dr_flac.h` (public domain or MIT-0),
and the LZMA SDK's decoder in `deps/lzma-26.02` (public domain). Not kept: its bundled zstd and miniz; Vitrine's own
from vcpkg are used instead (`CHDR_SYSTEM_ZSTD`, and `deps/miniz-3.1.2/miniz.h` is Vitrine's one-line header
forwarding to vcpkg's `miniz.h`). The sources are otherwise unchanged; the build is in `external/CMakeLists.txt`.

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Common

Small things that every layer uses. Nothing here knows of machines or of the program.

| File | What it is |
|---|---|
| `archive_reader.*`, `zip_reader.*`, `xz.*`, `compress.*` | archives and packed files: zip, 7z, RAR, LHA, gzip, bzip2, xz |
| `crc32.*`, `md5.*`, `sha1.*`, `sha256.*`, `hash.*` | checksums; firmware and media are known by their SHA-1 |
| `checksums.*` | the four that lists of files go by, together, for a file that is read in parts |
| `hash_blocks.h` | the blocks of 64 bytes that MD5 and SHA-256 take |
| `flac.*`, `recording_file.*` | reading FLAC, and the sound files that a recording can be |
| `rational.h` | an exact positive fraction, for clocks and frame rates |
| `least.h` | the least and greatest of a few values, quickly on every compiler |
| `mirrored.h` | where an address falls in a memory smaller than its place in the map |
| `long_path.*` | paths past the 260 characters that Windows allows |
| `legal.*`, `version.*` | the notices that the About windows show, and the version |

The tests are in `tests/unit/common`.

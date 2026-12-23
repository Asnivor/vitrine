<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# LHA archives

`.lha`, `.lzh` and `.lzs` archives read from memory: what the Amiga's WHDLoad packs come as, and the X68000's, PC-98's and
FM Towns' files.

`read_lha` gives each file and folder with its path, its date, and whether it came out whole: a file cut short, or one whose
checksum (CRC-16) is wrong, is marked and the rest are still read. It unpacks at most 512 MB. `archive_path` makes a path
from an archive safe: no way out of the archive's top.

## Where it comes from

The unpacking is Simon Howard's lhasa 0.4.0 (`external/lhasa`, ISC, unmodified). This folder is Vitrine's own; it was
`src/cores/amiga/whdload.cpp`'s until the media library needed it too.

## Who uses it

- `src/cores/amiga/whdload.cpp`: a pack must come out whole to be used.
- `src/media/contents/archives.cpp`: shows what is there.

## Tests

`tests/lha_tests.cpp`: archives made in the test (stored files, folders, a damaged file, one cut short, paths that try to
leave). The Amiga core's tests unpack real packs when they are there.

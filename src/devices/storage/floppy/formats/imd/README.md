<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ImageDisk IMD

Reads Dave Dunfield's `.imd` images: FM and MFM tracks, sectors of any size and in any order, deleted data and sectors with a
bad check. `parse_imd()` gives the tracks as the file has them, and `flux_from_imd()` a disk. The shared loader knows the format
by its header, so every core that uses the loader takes it; the Spectravideo's disks go by the parsed tracks.

`imd_from_flux()` writes one: the 8-inch machines' disks are saved so, as no plain sector image holds their first track's
single density beside the rest's double.

Vitrine's own, from the description in ImageDisk's manual. The tests (`tests/imd_tests.cpp`, tag
`[imd]`) build their images by hand.

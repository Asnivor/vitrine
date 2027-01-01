<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# From tape to +3 disk

Makes a +3 disk that starts by itself from a tape or from a running game.

| File | What it is |
|---|---|
| `tape_to_disk.*` | a tape that loads through the ROM: its files copied, and its BASIC rewritten to load them from the disk |
| `snapshot_to_disk.*` | any other: a snapshot, and a loader that restores it |
| `multiload.*` | games that load more later through the ROM: those loads are turned to the disk as well |
| `z80_asm.h` | a small assembler for the loaders |

See [`docs/tape-disk-panels-and-tape-to-disk.md`](../../../../docs/tape-disk-panels-and-tape-to-disk.md).

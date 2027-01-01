<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# A disk as bytes

What a filing system reads and writes: the bytes of a disk, or of one of its partitions, in the disk's own sector
order.

| File | What it is |
|---|---|
| `source.*` | a source, over a plain image, a hard disk too large to hold in memory or the sectors read from a flux image. It knows which bytes are bad |
| `edit_source.h` | the same, held so that it can be changed |

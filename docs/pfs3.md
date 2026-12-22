# PFS3: the format, as Vitrine reads it

The Professional File System is what most large Amiga hard disks use. Vitrine reads it with its own code
(`src/media/filesystems/pfs3`). The original source, pfs3aio, has a licence the GPL can't be combined with, so **nobody working on
this may read it or a port of it** ([`research/media-tool.md`](research/media-tool.md) lists them).

These notes come from the prose
[technical reference](https://github.com/Infiltrator-Projects/Filesystem-PFS3/blob/HEAD/docs/PFS3-TECHNICAL-REFERENCE.md) of the
Filesystem-PFS3 project (its document only, not its code), and were checked against real volumes. Numbers are big-endian. A
*sector* is the partition's block, usually 512 bytes; a *reserved block* is 1,024 bytes or more.

## Root block, at sector 2

| Offset | Size | Holds |
|---|---|---|
| 0 | 4 | `PFS\1` or `PFS\2`. The partition table may say `PFS\3` or `PDS\3`, which only names the handler |
| 4 | 4 | Features: bit 1 split anode numbers, 2 longer folder entries, 7 superindex, 10 long names, 11 large files |
| 20 | 32 | Name, its length first |
| 52, 56 | 4, 4 | Last and first sector of the reserved area |
| 64 | 2 | Bytes in a reserved block |
| 68, 72 | 4, 4 | Free sectors, and how many of them are always kept free |
| 84 | 4 | Sectors in the volume |
| 88 | 4 | Sector of the root extension (`EX`) |
| 96 | | Without a superindex: 5 bitmap indexes, then from 116 the anode indexes |

Reserved blocks start with two letters: `DB` a folder, `AB` anodes, `IB` an index of those, `SB` a superindex, `EX` the root
extension, `BM` and `MI` the bitmaps, `DD` deleted files.

## Anodes

An anode describes one run: its length in sectors, its first sector, and the number of the next anode (0 ends the chain). Twelve
bytes each, from offset 16 of an `AB` block, so 84 to a block of 1K.

- The block's number and the slot in it are the two halves of the anode's number when bit 1 is set; else its quotient and
  remainder by 84.
- An index block lists 253 anode blocks from offset 12. The indexes are listed in the root block, or, with a superindex, in
  the `SB` blocks that the root extension lists from offset 64.
- Anode 5 is the top folder. Numbers below 6 are the filing system's own.

## Folders

A folder's chain leads to `DB` blocks, whose entries start at offset 20; a length of 0 ends a block.

| Offset | Size | Holds |
|---|---|---|
| 0 | 1 | Length of the entry |
| 1 | 1 | Type: 2 folder, -3 file, 3 soft link, 4 and -4 hard links, -16 rollover file |
| 2 | 4 | Its first anode |
| 6 | 4 | Length in bytes |
| 10 | 6 | Days, minutes and ticks |
| 16 | 1 | Protection |
| 17 | | Name, its length first; then the comment, its length first |

With bit 2 set, the entry's last word says which of 11 further words are there, stored backwards before it: 0 and 1 the anode of
a link's object, 2 and 3 the owner, 4 and 5 the rest of the protection, 6 to 9 a rollover file's, 10 the length's upper 16 bits.

A hard link's own anode is no run of sectors: it holds the object's folder, the link's folder and the next link.

## How it was checked

On two real hard disks of 8 and 14 GB (five volumes, about 523,000 entries): the files, the reserved area and the space kept free
add up to the space in use; 22 archives taken off pass their own checksums; and of 1,574 files that both disks hold at different
places, 1,554 come out the same byte for byte. The other 20 differ between the copies; those looked at are icons, which hold their
position on screen. Links and rollover files don't occur on these disks: hard links are checked on a made-up volume only.

## Not done

- The deleted files (`DD`), which could be offered as such.
- Rollover files are read as they lie, not from their starting point.
- Writing. PFS3 moves its metadata and then publishes a new root block, so it needs care and tests against the real thing.

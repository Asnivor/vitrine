# The media library

What an image file is, and the files on it, for every machine Vitrine has. The research and the full plan are in
[`research/media-tool.md`](research/media-tool.md); this is what is built.

The library is `src/media` (`vitrine_media`). It depends on `common` and `devices` only, never on a core, the host or the
frontend, so that it can have a program of its own as well as a place inside Vitrine. For now `vitrine-cli media` uses it.

## Use

```
vitrine-cli media identify <file>
vitrine-cli media list <file> [folder] [--all] [--part N]
vitrine-cli media extract <file> [path] --to <folder> [--part N]
vitrine-cli media convert <file> <new file> [--format F] [--plan] [--allow-loss]
vitrine-cli media formats
```

- A zip is looked into, and its surest image used. A gzipped image is unpacked.
- `--part N` means one partition of a hard disk; without it, all of them.
- `extract` never replaces a file: a second `GAME` becomes `GAME (2)`. Names a disk could use to leave the folder, and names
  Windows reserves, are changed.
- `convert` writes a floppy disk in another format (`formats` lists them), taken from the new file's name or `--format`.
  It reads back what it made and compares it with the disk, sector by sector. Anything that isn't there is listed, and
  then nothing is written without `--allow-loss`. `--plan` only says what would be lost. A file that exists is never
  replaced.
- `--json` gives any of them to a script. The exit code is 1 if the file isn't known, or if a file came out damaged.
- Nothing here changes an image.

## How it works

1. **Registry** (`registry/`): every format, with its extensions, its machines and a test. An answer says how sure it is:
   *signature* (the format's mark), *contents* (what is inside holds together), *size* (size and name fit), *name* (only the
   extension says so) or *possible* (only the size fits). A guess is never shown as certain. Files that make sense settle a
   doubtful answer.
2. **Medium** (`medium/`): opens the file. Any disk becomes a flat run of bytes, a *source*, whether it was plain sectors, a
   flux dump, a D64 or a partition of a hard disk.
3. **Source** (`volume/`): reads bytes, and says if any of them couldn't be read from the disk. A large file is read as
   needed, so a hard disk of 14 GB opens in under a second.
4. **Filing systems** (`filesystems/`): list and read files from a source. A file with bad sectors, holes or a broken chain
   says so.

## What it reads

| Filing system | Disks |
|---|---|
| Commodore DOS | 1541 (35, 40 and 42 tracks), 1571, 1581, 8050, 8250 |
| AmigaDOS | OFS and FFS, floppies and partitions |
| PFS3 | Amiga partitions, with superindexes, links and large files ([pfs3.md](pfs3.md)) |
| FAT12, FAT16, FAT32 | with long names; Atari ST, MSX, Enterprise and PC, floppies and partitions |
| CP/M | the CPC's data and system formats, the +3's and the PCW's; +3DOS and AMSDOS headers are explained |
| TR-DOS | TRD and SCL, and any dump of one |
| +D, DISCiPLE, SAM DOS | sides by turns or one after the other; files come off without their nine-byte headers |
| Acorn DFS | BBC Micro, Electron and Atom; each side of a DSD is a volume |
| Apple DOS 3.3, ProDOS | 5.25-inch images in either sector order; ProDOS on any disk, with resource forks |
| Atari DOS 2 | and MyDOS with its folders; ATR and XFD |
| Macintosh MFS and HFS | names in UTF-8; a resource fork is listed beside its file as `name.rsrc` |
| ISO 9660 | CDs as ISO, CHD, or a cue sheet with its tracks beside it, with Joliet's long names |

Tapes are read the same way. Each file the machine's ROM saved is put together from its header and its blocks, and says so if a
block is missing or its check is wrong. What a game's own loader reads has no header, and is listed as `block 007`.

| Tape | Images |
|---|---|
| ZX Spectrum | TAP, TZX, PZX |
| Amstrad CPC | CDT |
| BBC Micro, Electron, Atom | UEF, and the Atom's own TAP |
| MSX, Spectravideo | CAS; an MSX's TZX (TSX) too |
| Dragon, Color Computer | CAS, whichever bit its bytes start at |
| Oric | TAP |
| Commodore | TAP: what the machine's own ROM saved, not a fast loader's data |

Partition tables: the Amiga's (RDB), the Macintosh's and the PC's (MBR, with logical partitions).

## How well it reads

A sample of 245 real disks that hold a known filing system, from 13 machines, gave about 7,500 files. 14 of them came off damaged,
each with its reason. The ones looked into were damaged, protected or cut short on the disk itself.

The same for 345 real tapes of nine machines gave about 3,400 files, 50 of them short of what their headers say. Many are
Dragon tapes that end without the end mark.

## Not yet

- Filing systems: SFS (Amiga), SpartaDOS, Opus, MDOS, ADFS, HFS Plus, QDOS, Human68k, and the rest of the plan's list.
- Looking inside DMS, ATX, ImageDisk and WOZ images. They are identified only.
- Tapes that are recordings of sound (WAV, CSW, WavPack), and the Atari's, the TRS-80's and other machines' tape images.
- A CHD of a hard disk: it says so, but can't be looked into. DFS disks with 62 files show the first 31.
- UNI-DOS's folders on a +D disk are listed but not opened.
- An ADF that boots its own way has no filing system, so it stays *likely*.
- Changing and creating images, converting tapes, hard disks and CDs, and the screens in Vitrine.

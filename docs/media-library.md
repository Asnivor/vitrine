# The media library

What an image file is, and the files on it, for every machine Vitrine has. The research and the full plan are in
[`research/media-tool.md`](research/media-tool.md); this is what is built.

The library is `src/media` (`vitrine_media`). It depends on `common` and `devices` only, never on a core, the host or the
frontend, so that it can have a program of its own as well as a place inside Vitrine. `vitrine-cli media` and the media
tool's window use it, both through `host/media/image_tool` for this computer's files and zips.

## Use

```
vitrine-cli media identify <file>
vitrine-cli media checksums <file>
vitrine-cli media list <file> [folder] [--all] [--part N]
vitrine-cli media extract <file> [path] --to <folder> [--part N]
vitrine-cli media convert <file> <new file> [--format F] [--plan] [--allow-loss]
vitrine-cli media formats
vitrine-cli media add <file> <files or folders>... [--folder F] [--part N] [--to <new file>]
vitrine-cli media delete <file> <path>... | rename <file> <path> <name> | make-folder <file> <name>
vitrine-cli media copy <file> [path]... --to <image> [--folder F] [--from-part N] [--part N] [--plan] [--allow-loss]
vitrine-cli media copy <tape> <n>... --blocks --to <tape>
vitrine-cli media blocks <tape>
vitrine-cli media delete-blocks <tape> <n>... | move-blocks <tape> <n>... <before> | fix-blocks <tape> <n>...
vitrine-cli media pause-block <tape> <n> <ms> | name-block <tape> <n> <name>       (each with [--to <new file>])
vitrine-cli media map <image> [--to new.png]                # tracks and sectors, and what is wrong with them; or a picture of the disk
vitrine-cli media bytes <image> [path] [--at N] [--count N] # a disk's bytes, or a file's; --blocks: a tape block's
vitrine-cli media write-bytes <image> [path] <bytes> --at N # text, or "A9 00"
vitrine-cli media find <image> <text or bytes>
vitrine-cli media view <image> <file> [way] [--to <new file>]   # as a listing, text, a picture or a sound
vitrine-cli media sound <tape> [n] [--to <new .wav>]        # what the pulses say, of the tape or of block n
vitrine-cli media compare <image> <image> [path [path]]     # exit 1 if they aren't the same
vitrine-cli media create [<kind> <new file>] [--label NAME] [--size MB] [--partition MB|rest[:NAME[:SYSTEM]]]...
vitrine-cli media format <image> --part N [--label NAME] [--to <new file>]
vitrine-cli media check <image or folder>                   # exit 1 if something is wrong
vitrine-cli media repair <image> <new image>                # a copy, with what can be put right put right
vitrine-cli media extract <folder> <new folder>             # every image in it; Report.txt says how each went
vitrine-cli media convert <folder> <new folder> --format F [--allow-loss]
```

- A zip (or 7z, RAR and so on) is looked into, and its surest image used. If none of its files is known by more than its name, or it is a WHDLoad
  pack, the zip's own files are shown. A gzipped image is unpacked.
- `--part N` means one partition of a hard disk; without it, all of them.
- `extract` never replaces a file: a second `GAME` becomes `GAME (2)`. Names a disk could use to leave the folder, and names
  Windows reserves, are changed.
- `convert` writes a disk, a tape, a hard disk or a CD in another format (`formats` lists them), taken from the new file's name or `--format`.
  It reads back what it made and compares it with the disk, sector by sector. Anything that isn't there is listed, and
  then nothing is written without `--allow-loss`. `--plan` only says what would be lost. A file that exists is never
  replaced.
- `create` makes a blank disk or tape. A disk is formatted as its machine does it, with a name where it can have one, and
  no two have the same number (the 1541's ID, the ST's serial). Without the rest it lists the kinds. A blank PC, MSX, Apple
  or Atari disk is for files: it has no system on it, and a PC one says so if a computer is started from it. Acorn's
  are the M and L discs of the BBC Master and the D disc of the Archimedes.
  Since 28 December 2026 also: ZX Microdrive, Opus Discovery, Didaktik 80, QL Microdrive cartridges and floppies, Color Computer, SpartaDOS, TI-99/4A (one
  side and two), Adam (disk and data pack), Apple Pascal, FLEX and North Star. Each was tried on its own machine, which
  listed it, saved a file on it and listed that.
- `--json` gives any of them to a script. The exit code is 1 if the file isn't known, or if a file came out damaged.
- `add`, `delete`, `rename` and `make-folder` change what is on an image: see below.
- `copy` puts files and folders of one image on another, disk or tape. What the other can't hold is listed, and then nothing
  is written without `--allow-loss`. A file whose name is there already is left out, and the exit code is 1.

## In Vitrine

**Media tool** at the foot of the start screen, or in the Machine menu. Open an image there, or drop one on the window.

- **Several at once**: each image opens in a tab of its own, with its own unsaved changes, undo and redo. **Side by side**
  shows two. Drop any number of files on the window: images are opened, others are put on the disk that is shown. With
  nothing open, the last twelve files are listed. Closing one with changes that aren't saved asks first, and so does
  closing Vitrine.
- **Copying**: pick files (Ctrl for more, Shift for a range) and drag them to the other side, onto a folder there or onto
  another image's tab; or **Copy to the other side**, or F5. What the other can't hold is said before anything is copied.
- **A tape's blocks**: **Blocks** shows them instead of its files. They are moved by dragging or with the buttons, deleted,
  renamed and copied to another tape.
- **Files**: what the image is and how sure that is, its partitions as tabs, its folders and files. Picking a file shows
  its text, or its bytes. Save one file, or all of them into a folder with the image's name.
- **Convert**: pick a format and Vitrine converts the disk, reads it back and lists what the format can't hold, before
  anything is saved.
- **Add files, New folder, Rename, Delete**: they change the disk in memory only, so the list shows how it will be. **Save
  changes** writes them to the image, **Save as a new image** leaves it alone, and **Discard them** goes back.
- **Tracks** (F4): each track of a floppy with its sectors where they lie, coloured by what is wrong with them. Picking one
  shows its ID, size, checks and the gap after it, and **Show its bytes** opens it.
- **Bytes** (F3): the bytes of the picked file or tape block, or of the whole disk with nothing picked. Hex digits change them;
  **Write** and **Fill** do more at once. They wait, in yellow, until **Make these changes**, which is one step to undo, and
  the image changes on Save. **Find** (Ctrl+F) takes text or bytes, `A9 00 ?? 8D`; **In every file** lists each place.
- **View** (Return, or a double click): the picked file as what it is, see "Files as what they are" below. Page Up and
  Page Down go through the files, Tab through the ways to see one; **Save it** writes a PNG, text or a WAV.
- **Check** (F6): what is wrong with how the files are kept, and what a repair would do about it. **Save a repaired copy**
  makes a new image and opens it; the one checked stays as it is.
- **Whole folder**: takes the files out of every image in a folder, checks them all, or converts them, with a report.
- **Format**: a hard disk's partition with nothing on it. It can be undone until it is saved.
- **Sound** (F8): a tape's wave, a recording's own or what the image stands for, or the picked block's. Under it is what the
  pulses say, block by block. The wheel or Up and Down go closer; Play (Space) plays the picked part, or from the line on.
  A block whose check is wrong is red, and **Put checks right** mends that in the list of blocks.
- **Compare** (F9), side by side: the two disks, with every file that differs, or the file picked on each. A file that differs
  opens to where.
- **New blank**: every kind `create` has. A hard disk's size is picked, and a PC's and an Amiga's are divided as the field
  says: `100 200:GAMES rest`.

| Key | |
|---|---|
| Ctrl+O, Ctrl+N, Ctrl+W | open, new blank, close this one |
| Ctrl+S, Ctrl+Shift+S | save the changes, save as a new image |
| Ctrl+Z, Ctrl+Y | undo, redo |
| Ctrl+D, Tab | two side by side; the other side |
| Ctrl+Tab | the next image |
| arrows, with Shift; Ctrl+A | pick files |
| Enter, Backspace | into a folder, out of it |
| F5, F2, F7, Insert, Delete | copy to the other side, rename, new folder, add files, delete |
| Alt+Up, Alt+Down | move a tape's blocks |
| Return, F3, F4, F8 | view a file, its bytes, the disk's tracks, a tape's sound |
| Ctrl+F, F6, F9 | find, check, compare |

For screenshots, `vitrine --media-tool <image> [--media-tool-do "row:3,convert,format:1"]` opens it with an image and clicks
through it (`--media-tool` can be given several times): `tab:N`, `close_tab:N`, `split`, `volume:N`, `row:N`, `row_add:N`,
`row_to:N`, `enter:N`, `up`, `blocks`, `file_list`, `copy`, `copy_yes`, `copy_no`, `drag:N`, `drop:N` (from 1; 0 is the pane
itself), `undo`, `redo`, `files`, `convert`, `format:N`, `create`, `blank:N`, `folder`, `rename`, `type:TEXT`, `name`,
`delete`, `answer:N`, `key:NAME`; for the closer look `map`, `map_track:N`, `map_sector:N`, `map_bytes`, `bytes`, `find`,
`goto`, `type_bytes`, `apply`, `next`, `find_all`, `compare`, `compare_line:N`, `wave`, `wave_part:N`, `wave_in`, `play`, `show`, `way:N`,
`next_file`; for the larger jobs `check`, `save_repaired`, `whole_folder`, `folder_work:N`, `folder_loss`, `choose_folder`,
`blank_size:N`, `parts:TEXT`, `format_volume`, `pause`. `row@1:2` means the second side.

## Changing an image

Files go on, come off and get new names on every filing system in the table marked *yes*. A name is fitted to the machine:
eight letters and three for MS-DOS, sixteen for a 1541, capitals where the machine has only those. If there is a file of
that name already, nothing is done.

- The machine is told what a file is by its ending or by what it had on another disk: `.prg`, `.seq` and `.usr` on a
  Commodore's; `.bas`, `.txt` and `.bin` on an Apple's; `.B`, `.C` on TR-DOS's. A file that needs a header of the machine's
  own (AMSDOS, +3DOS) goes on as it is.
- The changed image is read back before anything is written, and every file on it, changed or not, must be as it should be.
  If one isn't, nothing is written.
- Saving over an image keeps the first version beside it as `<name>.bak`, and replaces the file whole.
- An HFE is changed as it is; a track with a sector that changes is laid out again, with standard gaps.
- An image that keeps a disk's recording (SCP, MFI, IPF, G64 and the like) has to be converted to a plain one first. So has
  one in a zip or squeezed (ADZ): save it as a new image. D88, DMK, JV3, the Oric's own (MFM_DISK, ORICDISK), ImageDisk and
  FDI are changed as they are (`media/edit/recorded_sectors`): the sectors are written where the image has them, with their
  checksums, and gaps, marks and odd sectors stay. A disk whose tracks aren't all alike is refused.
- A sector that is protected or damaged is never written to; the tool says so.

Tried on the machines themselves: files put on new disks load on the C64, CPC, BBC Micro, MSX, Spectrum +3, Pentagon (TR-DOS)
and Apple II, and AmigaOS 1.3 and 3.0 start from Workbench disks whose startup file was replaced. The +D, ProDOS and
Atari DOS writers have only been checked by reading back.

## From one machine to another

One table (`media/edit/carry`) says what a file's type and addresses are in another filing system's words, so a copy does the
same whichever way it is made.

- **Where it loads and starts** goes between Acorn's, Apple's, TR-DOS, +D, SAM, Spectrum and MSX files as their own. The +3 and
  the CPC get +3DOS's or AMSDOS's heading, which is taken off again for the others. A Commodore's program has its address in
  its first two bytes.
- **A BASIC program** keeps its type and its starting line between disks of the same machine. On another machine's it is only
  bytes, and the tool says so.
- **Dates** are kept by FAT, AmigaDOS and ProDOS. **Folders** go where there are folders; elsewhere what is in them goes in with
  the rest.
- **On a tape** a file gets the header and blocks the machine's ROM saves: TAP, TZX, PZX, UEF, an MSX's CAS and MZF.
- **Blocks** go from one Spectrum tape format to another. One with its own speed becomes the ROM's on a TAP, which is said.

## A closer look

- **The map** (`media/look/disk_map`) reads a recording's own tracks: MFM, FM, a Commodore's GCR and an Apple's 5.25-inch
  GCR. A plain image has only its sectors' order, so theirs are drawn as the machine divides a track, and it says so. A sector
  that reads differently twice is weak. Hard disks and CDs have no map.
- **Search** (`media/look/byte_search`) finds text in any case, with the top bit set or not, and from four letters on in a
  Commodore's and an Atari's screen codes and a ZX81's characters. `"48 65"` in quotes is text.
- **Changing bytes**: a disk's go into its sectors; a file's are written as the file again, with its type and date. Only
  images whose files can be changed take either. The disks that can only be read are shown all the same.

## Checking and repairing

`media/check` reads every file and follows every list, chain and map, then says what is wrong and what a repair would do.
Each filing system that can be written has its own check (`FilingSystem::check`). So have ADFS, RT-11, TRSDOS, HP LIF, North
Star, Macintosh (MFS and HFS), VZ DOS, Sedoric and PFS3 disks. Of the others the files are only read, and the report says that.

- **What is looked for**: lists and chains that loop, leave the disk or have a wrong sum; blocks of two files; blocks in use
  that belong to none; a map of free blocks that doesn't agree with the files; counts, names and sizes that can't be.
- **Trifles** are told apart from faults, since many disks left their maker with them: blocks in use that no file has, for
  one. A repair frees those, and says that a game may keep something there.
- **A repair is made on a copy.** The files that had nothing wrong must be the same in it byte for byte, also after it is
  read back, or it isn't given. Of two files on the same block one is moved to blocks of its own.
- **What it can't do**: bring back what was written over; repair an image whose files can't be changed (recordings, images
  over 64 MB), or a disk so damaged that its filing system isn't recognised. An ADFS disk of the new map (E, F) and an Amiga
  disk with a directory cache are looked at but not repaired.

## Whole folders

`host/media/folder_job` goes through a folder and those within it. The results are laid out in the same way, and `Report.txt`
beside them says how each image went: done, partly (something damaged or lost), passed over, or failed. Nothing is written
over: what is there already is passed over, so a job that was stopped can go on. A format that can't hold all of an image leaves
it out unless losses are allowed.

## Hard disks

`media/create/hard_disk` divides and formats them. Only what isn't empty is written, so a disk of many gigabytes is made at once and
takes little room where this computer's disk can leave gaps.

| Kind | Partitions | Filing systems | Size |
|---|---|---|---|
| `pc-hard-disk` | 1 to 4, all primary; the first is started from | FAT12, FAT16 or FAT32, by size or as asked | 5 MB to 128 GB |
| `amiga-hard-disk` | 1 to 10, DH0 on; DH0 is started from | the fast filing system, or `ofs` | 5 MB to 4 GB |
| `st-hard-disk` | as many as fit, up to 256 MB each | FAT16, as TOS has it | 5 MB to 1 GB |
| `prodos-hard-disk` | one volume | ProDOS | 1 to 32 MB |

They have no system on them: a PC's needs `SYS`, an Amiga's its Workbench. `media format` empties one partition of an image of up
to 64 MB. They have been tried so:

- MS-DOS 6.22's `SYS C:` works on a disk of two FAT16 partitions, and the 386 then starts from it.
- An A1200 starts from an FFS disk with the files of Workbench 3.1 copied on, and lists them.
- FAT32, the ST's and ProDOS's were only checked by reading them back.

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

| Filing system | Disks | Can be changed |
|---|---|---|
| Commodore DOS | 1541 (35, 40 and 42 tracks), 1571, 1581, 8050, 8250 | yes |
| AmigaDOS | OFS and FFS, floppies and partitions | yes, but not with a directory cache |
| PFS3 | Amiga partitions, with superindexes, links and large files ([pfs3.md](pfs3.md)) | no |
| FAT12, FAT16, FAT32 | with long names; by the boot sector's own count of sectors and sides, whatever the tracks hold (ST disks of nine sectors on tracks of ten); Atari ST, MSX, Enterprise and PC, floppies and partitions; the MS-DOS disks of the RM Nimbus, the Mindset and the Compis, and the Philips :YES's DOS Plus ones | yes |
| Human68k | the X68000's disks (DIM, XDF), with their longer names; kana as they are, a kanji by its number | yes |
| CP/M | the CPC's data and system formats, the +3's and the PCW's, the Lynx's 200 KB disks, the Elwro 800 Junior's (CP/J), the Korvet's (KDI), the Tatung Einstein's (Xtal DOS, one side), and the Osborne 1's (both densities), the Kaypros', the Epson QX-10's, the IQ 151's, the Juku's and the Robotron A 5105's 800K, the Tiki 100's, the 380Z's, the alphaTronic PC's and the HCs', told by a directory in the place where theirs is; +3DOS and AMSDOS headers are explained | yes |
| TR-DOS | TRD and SCL, and any dump of one | yes |
| +D, DISCiPLE, SAM DOS | sides by turns or one after the other; files come off without their nine-byte headers | yes |
| Acorn DFS | BBC Micro, Electron, Atom and Acorn Systems 3 to 5; each side of a DSD is a volume | yes |
| Acorn ADFS | S, M, L, D, E and F disks and hard disks, old map and new, long names too; BBC Master, Electron, Archimedes, Risc PC and A7000, with RISC OS's file types and dates | yes for S, M, L and D old-map disks; E, F and hard disks are read-only |
| QDOS, SMSQ/E | the QL's 720K and high-density floppies and its Microdrive cartridges (MDV, MDI, Mdump) | QLAY's MDV cartridges and floppies |
| ZX Microdrive | the Spectrum's cartridges (MDR), with what SAVE says of each file | yes |
| Apple DOS 3.3, ProDOS | 5.25-inch images in either sector order; ProDOS on any disk, with resource forks | yes |
| UCSD p-System | the Apple II's in either sector order, and others with their words either way round | yes, while a file finds room in one piece |
| Adam EOS | the Coleco Adam's disks (DSK) and digital data packs (DDP) | yes |
| Atari DOS 2 | and MyDOS with its folders; ATR and XFD | yes, but not with MyDOS's larger maps |
| SpartaDOS | and BW-DOS, with folders, dates and files with gaps; ATR and XFD | yes |
| Opus Discovery | OPD | yes, while a file finds room in one piece |
| TI-99 DOS | the TI-99/4A's disks, up to 400K | yes |
| FLEX | the 6800s' and 6809s' | yes |
| North Star DOS | the Horizon's, single and double density (NSI) | yes, while a file finds room in one piece |
| HP LIF | Hewlett-Packard's: the Series 80's and others' disks | yes, while a file finds room in one piece |
| Sedoric | the Oric's, one or two sides, with the command the disk starts by itself; machine code keeps its address and whether it runs by itself | yes |
| MDOS | the Didaktik 40 and 80's D40 and D80 | yes |
| TRSDOS | the TRS-80's, single and double density: TRSDOS 2.3 and 6, LDOS, DOSPLUS, MULTIDOS and NEWDOS/80, and the Model III's TRSDOS 1.3 | yes, but not TRSDOS 1.3 |
| Sega Disk BASIC | the SF-7000's SF7 | yes |
| ExelDOS | the EXL 100's Exeldisk's (FD, TD0) | FD |
| FD-5 DOS | the Sord M5's FD-5 (DSK, EDSK) | no |
| NAS-DOS | the Nascom 2's (DSK), each side by itself | no |
| System 88 | PolyMorphic's Poly-8813's (PM), with its directories | yes |
| Lynx | the Camputers Lynx's own disks (LDF) | no |
| VZ DOS | the VTech Laser's and Dick Smith VZ's (DSK, DVZ); a `.vz` program goes on as BASIC or machine code, by its header | yes |
| PCOS | the Olivetti M20's own system | no |
| DragonDOS (and SuperDOS) | the Dragon's VDK, and JVC with or without its header; both copies of the directory are kept | yes |
| OS-9 (RBF) | the Dragon's and the Color Computer's, NitrOS-9's too: folders, dates and attributes. Disks whose map has a bit for several sectors are read only. A first track with fewer sectors than the others (the Dragon Beta's) is allowed for | yes |
| Agat DOS | the Agat's 840K disks (DSK, NIB, IM, AIM), Apple DOS 3.3 with 21 sectors, and Russian names | no |
| ABC-DOS, UFD-DOS | the Luxor ABC 80 and ABC 800's disks (ABC 830, 832 and 838), whichever order the image has their sectors in; the lengths are whole sectors, as the DOS keeps no others | no |
| RT-11 | the disks of the UKNC, the DVK and the BK (DSK, IMG, BKD) in DEC's system, FODOS and RAFOS too; and an RX01's 8-inch disk, whose image has its sectors as they lie | no |
| HDOS | the Heathkit's hard-sectored disks (H8D) | no |
| CP/M on the Heathkit's and the IMSAI's disks | H8D and the IMSAI's DSK, their sectors put in CP/M's order | no |
| Microsoft's disk BASICs | the Color Computer's Disk BASIC, Thomson's DOS (each side a volume of its own), F-BASIC on the FM-7, N88-BASIC and N-BASIC on the PC-88 and PC-98; one reader with a table of layouts | the Color Computer's only |
| Macintosh MFS and HFS | names in UTF-8; a resource fork is listed beside its file as `name.rsrc`, and is saved with it | no |
| PlayStation memory card | whole cards plain, from a DexDrive or Connectix' program, and a PSP's `.vmp` (that one read only, as it is signed): the saves with their titles and icons. A save goes on from an `.mcs`, `.psx`, `.psv` or a file by itself, and gets the name it has inside. A check puts wrong checksums and lost blocks right | yes |
| Saturn backup memory | the console's 32K and the cartridge's 512K, plain or with a byte before each, or one after the other (`.sav`): the saves as `.bup` files, which keep comment, language and date | yes |
| Mega-CD backup RAM | the console's 8K and the cartridge, with the codes that guard its directory and some of its saves | yes; everything is written anew, so not while a save is damaged |
| Visual Memory | the Dreamcast's, plain or turned round (`.dcm`): its files as `.dci`, which keep name and date. A `.vms` can go on too | yes |
| ISO 9660 | CDs as ISO, CHD, or a cue sheet with its tracks beside it, with Joliet's long names | no |

Tapes are read the same way. Each file the machine's ROM saved is put together from its header and its blocks, and says so if a
block is missing or its check is wrong. What a game's own loader reads has no header, and is listed as `block 007`.

| Tape | Images |
|---|---|
| ZX Spectrum | TAP, TZX, PZX |
| Amstrad CPC | CDT |
| BBC Micro, Electron, Atom | UEF, and the Atom's own TAP |
| MSX, Korvet, A 5105, PK8000, Spectravideo | CAS; an MSX's TZX (TSX) too |
| A 5105 | BAS: a program as its disks have it, which goes into the machine as a recording |
| Dragon, Color Computer | CAS, whichever bit its bytes start at |
| Oric | TAP, and TA1 to TA9 |
| Atari 8-bit | CAS |
| TRS-80 | CAS, at 500 baud, of Level II and Level I |
| ZX Spectrum, Amstrad CPC, Commodore | sound recordings: WAV, CSW, WavPack |
| Commodore | TAP: what the machine's own ROM saved, not a fast loader's data; T64 and P00 |
| KC 85 | KCC, KCM, SSS, and TAP and TP2 with several files |
| Thomson MO and TO | K7 |
| Sharp MZ | MZF, MZT, M12 |
| Primo | PTP, PRI |
| Galaksija | GTP |
| PC-8801, PC-6001, MULTI 8 | CMT, T88, P6, P6T and CAS |
| Radio-86RK and its relatives, Specialist, Orion-128, UT-88 and Micro-80 | RK, RKR, RKA, RKU, RK8, GAM, PKI, RKS, RKO and the like |
| APF Imagination Machine | CAS, CPF, APT, known by their size and sum |
| Bally Astrocade | PRG, as a listing |
| PK-01 Lviv | LVT, LVR, LV0 to LV5 |
| Sanyo PHC-25 | PHC |
| DAI | DAI, and the same files as BAS, BIN and TAB |
| Vector-06C | ROM, R0M, VEC; CAS and BAS |
| PMD 85 | PTP, PMD, 02B |
| alphaTronic PC, 380Z, LINK 480Z | sound recordings only: WAV, CSW, WavPack |
| NABU PC | the network's programs: NABU, PAK, NPZ |
| Ondra | TAP: the ViLi system's files, put together from their blocks; BIN: the pieces of memory in a program for the OndraSD |
| IQ 151 | HEX and MON: the machine code in a text; its BASIC programs (BAS, TXT) are plain texts |
| HomeLab | HTP |
| Orao | TAP |
| HP-85, HP-86B | HTI: a DC100 cartridge is known by its header; LIF disks (LIF, HPI, DSK) by their first bytes. The files on both are listed, a BASIC program as the bytes the machine keeps |
| National JR-100, JR-200 | PRG; CJR |
| Hitachi Basic Master Jr, Level 3 | BIN and S-records (S); L3 |
| Memotech MTX | MTX |
| ZX81, ZX80 | P, P81, O |
| Sol-20 | SVT: the text form of its tapes, with their addresses |
| Heathkit | H8T: listed as a tape, its records not yet read as files |
| Exidy Sorcerer | TAPE, TAP: the monitor's own files, with their addresses |
| Sord M5, VTech Laser and VZ, Colour Genie, TVC, P2000T, Nascom | CAS (and the VTech's CVZ): the files with their addresses, their sums checked where the format has them |
| VG 5000, Hector and Interact | K7, CIN; and the Hector's Forth screens (FOR) |
| EXL 100 | K7: the tape's bits as they were sent, not yet the files in them |
| Aquarius | CAQ |
| Jupiter Ace, Lynx, Microbee | TAP |
| Sharp X1 | TAP and CAS: decoded from the signal |
| SC-3000 | BIT |

CAS, TAP and K7 mean something else on each machine, so these are told apart by what the machine's ROM writes first. Four of
them (Nascom, the X1's two and the EXL 100) have too little of that to go by, and are known only under their own extension.

Files that are no disk or tape show their parts as files, and what they say of themselves above them.

| Archives | What is shown |
|---|---|
| LHA, LZH | folders and files, each file's checksum tried. A WHDLoad pack also shows the title, copyright and installer its slave gives |
| zip, 7z, RAR, a file packed by gzip, bzip2 or xz | folders and files, when there is no image in it |
| AIFF sound | the same sound as a WAV |

| Cartridges and ROMs | What is shown |
|---|---|
| Commodore: CRT (C64, C128, C65, VIC-20, C16, CBM-II) | the kind of cartridge, its name, and each chip with its bank and address |
| Atari 8-bit: CAR | the board, whether its sum is right, and the ROM |
| Amstrad Plus and GX4000: CPR | each 16K bank |
| Timex 2068: DCK | each 8K of the dock, and whether it is ROM or RAM |
| IBM PCjr: JRC | the ROM, and the address it goes to |
| TI-99/4A: RPK, and the G, C and D files | the board, and the ROM for each socket |
| Atari ST: STC | the ROM without its heading |
| ROMs that their machine looks for a mark in: MSX, ColecoVision, C64, C128 and VIC-20, Acorn, QL, Amstrad CPC | the title, version and copyright, or where it starts, as far as the ROM says |
| Any other ROM (ROM, BIN, CRT of the TVC, CV, SG, COL, CCC, DGN, MX1, MX2, M5, M7, F128, and the VIC-20's 20 to B0) | its size, CRC-32 and SHA-1, and the machines with a slot that takes such a file |

A ROM with no mark is known by its name only, so a file of another kind under that name is shown as one.

| Snapshots | What is shown |
|---|---|
| ZX Spectrum: SNA, Z80, SZX | the machine, its registers and ports, each bank of memory and the screen |
| ZX Spectrum: SCR | a screen by itself |
| ZX81: COL, CHR | EightyOne's files of a game's colours and characters, known by their first element |
| ZX Spectrum: RZX | who made it, how long it runs, and each snapshot in it |
| Amstrad CPC: SNA | the version, registers and each 64K of memory |
| Jupiter Ace: ACE; Galaksija: GAL; Exidy Sorcerer: SNP; Microtan 65: M65, DMP; Primo: PSS; ZX Spectrum Next: NEX | the registers and the memory |
| Nascom: NAS | memory as text: each run of addresses. Files whose lines end in 1F are read too |

| Programs | What is shown |
|---|---|
| VTech Laser and VZ: VZ | the program, whether it is BASIC, and where it goes |
| Primo: PP; Microtan 65: HEX (Intel's and the Zillion emulator's) | the program and where it goes |
| Atari 8-bit: XEX, COM, EXE, OBX | each block of memory, where it starts, and what it calls while it loads |
| Commodore, Commander X16: PRG | the program, where it goes, and how many lines of BASIC it has |
| Amstrad CPC: a file with its AMSDOS heading (BIN, BAS) | its name and type, where it goes and starts, and its bytes without the heading |
| TRS-80: CMD | its name, each block of memory, and where it starts |
| Acorn Atom: ATM; Memotech MTX: RUN; Orion-128: BRU, ORD, ORI, RKO; Super-80: QL; Z 1013: Z80, Z13, TAP | its name and type, where it goes and starts, and its bytes |
| KIM-1: KIM; KIM-1, SYM-1 and AIM 65: PTP, HEX, TXT (MOS paper tape, Intel's HEX or a plain listing of bytes) | the program and where it goes |
| Instructor 50: PGM | the bytes, and where it starts |
| Microbee: MBP, MBN | the bytes (known by the name only) |
| Microbee: BEE, COM, MWB | the bytes, and where the machine puts them (known by the name only) |
| Luxor ABC 80 and ABC 800: BAC | the program's bytes (known by the name only) |
| Ohio Scientific: LOD | the memory it types to the monitor, and the rest as text |
| Amiga: programs | each hunk, with its kind of memory |
| Atari ST: PRG, TOS, TTP, APP | the code and the data, and the sizes of the rest |

| Music | What is shown |
|---|---|
| AY (ZXAYEMUL) | the author, each tune with its name and length, and each tune's blocks of memory |
| SID (PSID and RSID) | the title, author and release, the tunes, the clock and SID it was written for, and the C64's memory |
| VGM and VGZ | the title, game, machine, author and date, the chips, the length, and the log unpacked |
| Modules: PT3, PT2, STC, and E-Tracker's ETC, COP, M and SNG | the title, author and tracker, the chip and the length |

A PT2 or a Sound Tracker STC has no mark, so it is known by its name; the Atari ST's STC cartridges are told apart by their size.

Images of a disk's magnetic cells or of a protected disk are read back to sectors first: WOZ and NIB (Apple), ATX and DCM (Atari 8-bit),
ImageDisk, the Commodore's NIB and NBZ, the SAM Coupé's SAD, SDF and SBT, the TRS-80's DMK, JV1 and JV3, the Archimedes' APD and JFD, and the flux formats. The Amiga's packed disks (DMS, ADZ) and hard disks (HDZ) are unpacked first. A protected disk may then have sectors that can't be read; the tool says so.

| Disks of one machine or two | What is shown |
|---|---|
| Jupiter Ace: DTI (Deep Thought); ZX81: LARK (Larken LDOS) | their files, by the DOS's own catalogue |
| Sharp MZ: QD, QDF, MZQ (Quick Disk) | the files with their addresses, each block's sum checked |
| Acorn DFS: FSD; PC-98: DCP, DCU, FLP, TFD, DUP and D98 | the sectors, and the filing system where it is one above |
| RM Nimbus: FLP (a header of 13 bytes before the sectors) | the sectors, and the files on them |
| APF: DSK (69,632 bytes) | the sectors; what BASIC keeps on them isn't read yet |
| Compucolor II: CCVF | the File Control System's files, read out of the tracks' serial signal |
| Macintosh: MOOF | the sectors of a 400K or 800K disk, and its files |
| Macintosh: MOOF, A2R | the sectors of a 400K, 800K, 720K or 1.44 MB disk (an A2R's: 400K or 800K), and its files |
| VTech: DSK, DVZ; Exidy Sorcerer: DSK; Colour Genie: CGD | the sectors without what the format puts round them |
| Microbee: SS80, DS40, DS80; Hector: HE2, HE7, HE8, HMD; Memotech: MFLOPPY, MFL; Sharp X1: 2D; Orion-128 and Specialist: ODI; Thomson: QD | the sectors, laid out by the name and the size |
| Adam: DDP | the tape's blocks in their order |
| HxC's and KryoFlux's streams: HXCSTREAM, RAW | the sectors of the one track that the file has |

Partition tables: the Atari ST's (with extended partitions), the Amiga's (RDB), the Macintosh's, the PC-98's and the PC's (MBR, with logical partitions). The PC-98's
hard disks may be HDI, NHD, SLH, THD or Virtual98's HDD.

## How well it reads

**The whole of it, 23 December 2026:** up to 60 files of every type in each of 98 folders of real files, 22,308 in all. None
crashed it. 15,905 were known: 8,652 for certain, 1,405 likely, the others possible or by their name only. Of the 6,403 it didn't know, 52 have a type
that their machine takes, 23 of them BASIC listings on a CPC; the rest are the other parts of games and archives. 13,435 had contents to take out and gave 104,552 files; with 253 of them something was missing
or damaged. A few were taken for something they are not, as *certain*: some of the TRS-80's loose files for MZF, CMD or Colour Genie tapes, the EXL 100's `.bkp`
for a Super-80 program, a TVC file for a DMK disk. The tests for those are stricter since, and 150 real DMK disks and 477 of 500 real CMD
programs still pass them.

Before that, by kind:

On 23 December 2026 the newer readers were run over what is here: 993 ADFS disks gave 38,900 files, 97 of 104 X68000 disks 5,300, and all
48 of the QL's disks and cartridges 320. All 23 of the Atari ST disks here that have files give them, after some that say they have no
reserved sectors were let in, as TOS does. What didn't read is a game's own format, or damaged or cut short on the disk.

A sample of 245 real disks that hold a known filing system, from 13 machines, gave about 7,500 files. 14 of them came off damaged,
each with its reason. The ones looked into were damaged, protected or cut short on the disk itself.

The same for 345 real tapes of nine machines gave about 3,400 files, 50 of them short of what their headers say. Many are
Dragon tapes that end without the end mark.

The smaller machines' tapes were run over up to 80 real files of each type: 1,615 files, of which 29 weren't recognised
at first. Most of those were formats' own variations, which are read since; the rest are mostly programs without a heading.
No block's sum was wrong where a format has them.

The TRS-80's disks were run over TOSEC's collection: 1,894 of 2,334 images opened and gave 35,692 files. The few of the
others looked at were games that start by themselves, or had a directory of their own kind. All of a sample of 28 Lynx
disks opened, and all but two of 27 SF-7000 disks, which hold other systems.

Microsoft's disk BASICs, 2026-12-23: 765 of 852 Thomson files, 265 of 319 of the Color Computer's, 64 of 232 of the
FM-7's, 996 of 4,018 of the PC-88's and 20 of 356 of the PC-98's hold such a disk. Of the Thomson's and the Color
Computer's, none of the others has a directory where one would be; 32 of the PC-88's have something like one that isn't
read. Of 3,298 disks of 50 other machines one was taken for one of these, and it is: an X1 game with a PC-88 directory.
Two or more disks in one D88 or D77 file are shown as volumes; 50 of the 232 FM-7 files are such.

## Converting a tape

| From | To |
|---|---|
| TAP, TZX/CDT, PZX | TZX, TAP, WAV, CSW |
| a sound recording (WAV, CSW, WavPack) | TZX, TAP, C64 TAP, WAV, CSW |
| UEF, CAS, the Oric's and Commodore's TAP | WAV, CSW, to play to a real machine |

A recording's data is found by its tone, its sync and its bits, whatever their speed, so a WAV becomes the ROM's own blocks
and turbo blocks in a TZX, not a list of pulses. Pulses that are no data go into a TZX exactly as they are. A TAP only
holds what the Spectrum's ROM saves: the rest is listed as lost. Every tape written is read back, and its blocks and
pulses compared with the ones it came from.

On 23 December 2026 twelve Spectrum and CPC tapes went to a WAV and back to a TZX. The ones without protection came back
with nothing different, and Speedlock's with every block at its own speed and at most 0.03% of their pulses otherwise. A
recording of more than 64 MB (about 25 minutes) is too long to convert.

## Converting a hard disk or a CD

A hard disk in a CHD or an RS-IDE file (HDF) is looked into like a plain one, and can be written as a plain one, every
sector in its order, or as a CHD: compressed (zlib), or not, which is the kind that MAME can write to. The disk's size
doesn't matter; it is written a piece at a time. A CD, from a CHD, a cue sheet or an ISO, becomes an ISO (its first data track; the music is listed as
lost) or a cue sheet with one BIN beside it that holds every track. The subcode a few discs keep graphics in isn't kept.

## Not yet

What the media library can't do yet is in the issue tracker, under [`area: media`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+is%3Aopen+label%3A%22area%3A+media%22).

## Files as what they are

`src/media/preview` turns a file's bytes into something to look at, from what the filing system says of it (its name,
its type, the disk's machine) and from what the bytes themselves say. `host::FileView` puts the ways together for the
window and for `media view`.

- **BASIC listings** (`basic_listing`): the Spectrum's, SAM's, the ZX81's, Commodore's (2, 3.5, 4, 7 and the C65's 10),
  Applesoft and Integer BASIC, the BBC's (V's words too), Locomotive's, MSX's, GW-BASIC, the Dragon's and the Color Computer's, the
  Oric's, Atari's, the TRS-80's and Thomson's. The words are in `basic_words`. A program is one only if its whole
  structure agrees, unless its disk says that it is; protected ones aren't listed. A bare number such as `{93}` is a
  code that can't be shown. Not listed yet: NEC's, Fujitsu's, Sharp's and the KC 85's.
- **Pictures** (`picture`): PNG, GIF, BMP, PCX, TGA, ILBM (with HAM and half-brite), JPEG and MacPaint; the screens of
  the Spectrum, the Timex, SAM, the CPC, the C64 (Koala, Advanced Art Studio, Drazpaint, Art Studio, Doodle and Hi-Eddi),
  the Apple II (hi-res and double hi-res, including `.DHGR`, `.DHR` and `.A2FC`), the Atari ST (Degas and packed Degas,
  Tiny, and NEOchrome) and 8-bit (`.GR8`, `.MIC` and `.GR9`), the MSX, the BBC, the Oric and the PC's CGA. A screen that
  was saved without its mode or its colours is shown in the machine's first ones, and the other modes can be picked.
- **Text** (`machine_text`) in the machine's own characters: PETSCII, ATASCII, the Apple II's, code page 437 and others.
- **Sounds** (`media/sound/sample`): WAV, 8SVX, AU and VOC are played here. A tune (.ay, .sid, .vgm, a tracker's) is
  given to Vitrine's jukebox: its players are parts of the cores, which `vitrine-media` doesn't have.

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# A media tool for Vitrine: feasibility, features and shape

Research only, 2026-12-22, against `main` at `8d28273`. No code was changed or built. File and line references are to
that commit and will drift. "Not checked" marks anything I did not confirm at its source.

## Summary

**It is feasible, and more of it exists than expected.** Vitrine already reads some 40 disk and flux formats and
about 45 tape formats, plus cartridges, snapshots, Quick Disks, Microdrives, hard disks and CDs. It already lists the
files on about 15 filing systems. The vendored vAmiga code also contains a full read-and-write implementation of
AmigaDOS OFS/FFS and Commodore 1541 DOS, with formatting, checking and repair, which Vitrine barely uses.

Four things are missing:

1. **One way to say what a file is.** Identification is spread over the shared loader and about 40 cores. In my checks
   `disk-info` called a CoCo disk "+3DOS", and described Apple, TRS-80, Atari, MSX and Oric disks as 40-track,
   9-sector disks.
2. **Files in and out.** The shared analysis lists files but cannot extract them. Outside vAmiga, few filing systems
   can be read as files, and fewer written.
3. **Writers.** There is no TAP, TZX, CDT, PZX or UEF writer, and none for HFE, SCP, TD0, IMD, UDI or IPF.
4. **Honest conversion.** Several sector-image writers turn an unreadable sector into zeros and say nothing.

**Recommendation: both, in order.** Build a UI-free library, `src/media` (`vitrine_media`), and give it three users:

- `vitrine-cli media ...`, from the first stage;
- a **Media workshop** screen in Vitrine, opened from the start screen and from the tape and disk panels;
- later, and only if wanted, a small separate `vitrine-media` program that shows the same screens.

Keep it a static internal library. A public DLL with a stable interface would be a second product to support.

**First version: a trustworthy viewer that can also extract, convert and create.** It opens anything Vitrine reads,
says what it is and why, shows its structure, extracts files, converts with a written loss report through the writers
that exist, and makes blank media. It never changes the file it opened. Editing comes next, one filing system at a
time.

**Biggest obstacles:** headerless images that look alike; parsers buried in cores; four or more disk models; the
tape reader discarding what an editor needs; and scope, because each filing system is a small project.

---

## 1. What Vitrine reads and writes today

R = reads, W = writes. "Shared" means `src/devices/storage`; the rest is inside a core.

### 1.1 Floppy images, shared

Files are under `src/devices/storage/floppy/formats/`, most in a folder per format (`dsk/`, `d88/`, `acorn/`...).

| Format | Extensions | R | W | Where | Notes |
|---|---|---|---|---|---|
| CPC DSK / EDSK | dsk, edsk | yes | EDSK only | `dsk_format.cpp:164`, `:176` | A plain DSK is saved as EDSK |
| Raw sectors | img, dsk | yes | no general writer | `sector_formats.cpp:42` | Needs a geometry |
| MGT / IMG | mgt, img | yes | yes | `sector_formats.cpp:81`, `:102` | `.img` is always written in MGT side order |
| Opus | opd, opu | yes | yes | `sector_formats.cpp:128`, `:146` | |
| Didaktik | d80, d40 | yes | yes | `sector_formats.cpp:196`, `:205` | |
| TRD / SCL | trd, scl | yes | TRD only | `sector_formats.cpp:288-388` | An SCL is saved as TRD |
| UDI | udi | yes | no | `sector_formats.cpp:388` | Compressed UDI refused |
| FDI (Spectrum) | fdi | yes | no | `sector_formats.cpp:431` | |
| Teledisk | td0 | yes | no | `td0_format.cpp:288` | FM and multi-volume refused |
| D88 / D77 | d88, d77, 88d | yes | yes | `d88.cpp:47`, `:129` | |
| Sharp 2D | 2d | yes | yes | `d88.cpp:107`, `:114` | |
| Commodore 1581 | d81 | yes | yes | `d81.cpp:29`, `:55` | |
| Acorn 8-bit | ssd, dsd, ads, adm, adl, adf | yes | yes | `acorn_formats.cpp:334`, `:298` | |
| Acorn FSD | fsd | yes | as SSD/DSD | `acorn_formats.cpp:110` | Protection lost on save |
| Archimedes | adf, apd, jfd | yes | ADF only | `archimedes_formats.cpp:60-172` | Writer **refuses** damaged sectors (`:190`) |
| Atari ST | st, msa, dim | yes | yes | `st.cpp:142`, `:164` | Writer refuses damaged sectors (`:203`) |
| Pasti | stx | yes | no | `stx.cpp:209` | |
| JVC / VDK | dsk, jvc, vdk | yes | yes | `jvc_vdk.cpp:80-151` | |
| Oric | dsk | yes | yes | `oric_formats.cpp:212`, `:225` | |
| SAM | sad, sdf, sbt | yes | no | `sam_formats.cpp:61`, `:114`, `:159` | |
| Sorcerer | dsk | yes | yes | `sorcerer_formats.cpp:86`, `:112` | |
| Commodore D64, D71, G64, G71 | same | yes | yes | `../media/gcr_disk.cpp:188-371` | |
| NIB / NBZ | nib, nbz | yes | as G64 | `nib.cpp:150` | |
| P64 | p64 | yes | yes | `p64.cpp:391`, `:413` | The only flux-level writer |
| Apple DO, PO, NIB, WOZ | do, po, dsk, nib, woz | yes | yes | `../apple/apple_disk.cpp` | |
| IPF, CT Raw | ipf, ctr, raw | yes | no | `ipf_format.cpp:127`, `ct_raw_format.cpp:225` | IPF record CRCs are not checked |
| HFE v1, v2 | hfe | yes | no | `hfe_format.cpp:88` | v3 refused |
| SuperCard Pro | scp | yes | no | `scp_format.cpp:130` | Extended mode refused |
| KryoFlux, HxC stream | raw, hxcstream | yes | no | `flux_tools.cpp:159` | Whole sets only |

### 1.2 Floppy images inside cores

| Core | Formats | R | W | Where |
|---|---|---|---|---|
| Adam | DSK, DDP (tape) | yes | DSK | `adam/disk.cpp:93`, `:110` |
| Atari 8-bit | ATR, XFD, DCM, ATX | yes | ATR | `atari800/disk_image.cpp`, W `:147` |
| Amiga | ADF, ADZ, DMS, IPF, EXE | yes | via vAmiga | `amiga/amiga_media.cpp:15` |
| Colour Genie | DSK, CGD | yes | yes | `cgenie/disk.cpp:245`, `:264` |
| Einstein | DSK | yes | yes | `einstein/disk.cpp:83`, `:98` |
| Enterprise | raw | yes | yes | `enterprise/enterprise.cpp:150` |
| Hector | HE2, HE7, HE8, HMD | yes | yes | `hector/hector.cpp:1654`, `:1686` |
| Jupiter Ace | DTI | yes | yes, and blank | `jupace/dti.cpp:51`, `:109`, `:138` |
| Lynx | LDF | yes | yes | `lynx/disk.cpp:114`, `:128` |
| M5 | DSK | yes | yes | `m5/m5.cpp:232`, `:249` |
| Microbee | DSK, SS80, DS40, DS80 | yes | yes | `microbee/disk.cpp:89`, `:129` |
| MSX | DSK | yes | yes | `msx/disk.cpp:215`, `:236` |
| MTX | MFLOPPY | yes | yes | `mtx/sdx.cpp:240`, `:269` |
| PET, CBM-II | D64, D80, D82 | yes | yes, with file save | `pet/media.cpp:357`, `cbm2/media.cpp:155` (near duplicates) |
| SF-7000 | SF7 | yes | yes | `sc3000/sf7000.cpp:156`, `:163` |
| SVI | DSK, IMD | yes | DSK | `svi/disk.cpp:167`, `:187` (the only IMD reader) |
| Thomson | FD, SAP | yes | yes | `thomson/disk.cpp:170` |
| TI-99/4A | V9T9, PC99 | yes | yes | `ti99/disk.cpp`, W `:604` |
| TRS-80 | JV1, JV3, DMK | yes | yes | `trs80/disk.cpp:66-177`, W `:397` |
| TVC | DSK | yes | yes | `tvc/hbf.cpp:176`, `:193` |
| Laser/VZ | DSK, DVZ | yes | yes | `vtech/disk.cpp:74`, `:100` |
| ZX81 | LARK | yes | yes, and blank | `zx81/zx81_disk.cpp:63` |

### 1.3 Tapes

**Shared readers** (`src/devices/storage/tape/formats/`, a folder per format): TAP (`tap_format.cpp:23`), TZX/CDT/TSX
(`tzx_format.cpp:784`), PZX (`pzx_format.cpp:30`), CSW (`csw_format.cpp:29`), WAV and WavPack (`wav_format.cpp:42`,
`:85`), UEF (`uef_format.cpp:161`), Dragon/CoCo, MSX and SVI CAS (`cas_format.cpp:93-101`), RK family
(`rk_cas_format.cpp:82`), KC85 family (`kc_cas_format.cpp:228`), Hector (`:158`), Oric TAP (`:114`), PC-6001, PC-88
T88/CMT, FM-7 T77, and C64 TAP (`c64tap_format.cpp:160`).

**Shared writers: two.** CSW v2 (`tape_formats.cpp:153`) and C64 TAP (`tape_formats.cpp:195`).

**Readers inside cores:** Aquarius CAQ, Atari CAS, C64 T64/PRG/P00, Colour Genie, EXL 100 K7, Galaksija GTP, Jupiter
Ace TAP, Lynx TAP, M5, MC-10, Microbee, MTX, Sharp MZF/M12/MZT, Nascom, OSI, P2000T, SC-3000 BIT, Thomson K7/K5,
TRS-80, TVC, VG5000, VIC-20, Laser CAS/CVZ, X1, ZX80 O/P and ZX81 P/81.
**Writers inside cores:** C16, VIC-20 and PET TAP, Atari CAS, OSI LOD and WAV.

### 1.4 Everything else

| Medium | Formats | R | W | Where |
|---|---|---|---|---|
| Hard disk (Amiga) | HDF, HDZ | yes | yes, or a `.vtd` changes file beside it | vAmiga, `host/media/image_changes.cpp` |
| Hard disk (ATA) | RS-IDE HDF, raw | yes | yes, whole image in memory | `ata/ata_device.cpp:34`, `:164`; SAM, MTX |
| CD | CUE/BIN, ISO, CHD | yes | no | `optical/cd_image/cd_image.cpp:246-341` |
| Quick Disk | QD, QDF, MZQ | yes | QD, QDF, blank | `quickdisk/quickdisk.cpp:106-284` |
| Microdrive | MDR | yes | yes | `zxspectrum/hardware/interface1.cpp:30` |
| Cartridge | CRT, CPR, RPK, DCK, CAR, raw ROMs | yes | CRT (`c64/cartridge.cpp`) | `devices/storage/cartridge` |
| Spectrum snapshot | SNA, Z80, SZX | yes | Z80, SZX | `devices/storage/snapshot/zx_spectrum/zx_snapshot.cpp` |
| Other snapshots | CPC SNA, ACE, GAL, NAS, SNP, VZ | yes | no | `devices/storage/snapshot`, `devices/storage/program` |
| Input recording | RZX | yes | yes | `devices/storage/snapshot/zx_spectrum/rzx.cpp` |
| Music | AY, SID, PT3, VGM and others | yes | AY, SID | jukebox |

There are no ZX wafers or QL Microdrives on `main`. The unmerged X68000, x86, Mac, Apple IIGS, QL and PC-98/FM Towns
work will bring XDF, DIM, HDM, 2MG, DiskCopy 4.2 and SCSI images. **It makes sense to settle the library's interface
before those merge**, so that their parsers do not land in cores.

### 1.5 Which core accepts what

| Core | Disk and disc | Tape | Other |
|---|---|---|---|
| adam | dsk | ddp | col, rom, bin |
| amiga | adf, adz, dms, ipf, exe, img | - | hdf, hdz, lha, cue, chd, iso |
| amstradcpc | dsk, edsk, ipf, hfe, scp, udi, fdi, raw, ctr, td0 | cdt, tzx, csw, wav | cpr, sna, bas, bin |
| apple2 | dsk, do, po, nib, woz | wav, csw | - |
| aquarius | qd, qdf, mzq | caq, wav, csw | bin, rom |
| archimedes | adf, jfd, apd, scp, ipf | - | - |
| atari800 | atr, xfd, dcm, atx | cas, wav | car, rom, xex |
| atarist | st, msa, dim, stx, ipf, scp, hfe | - | prg |
| atom | ssd, dsk | uef, csw, wav | atm, tap |
| bbcmicro, electron | ssd, dsd, fsd, adf, ads, adm, adl, hfe, scp, ipf, td0 | uef, csw, wav | rom (Electron) |
| c64, c128 | d64, d71, d81 (C64), g64, g71, nib, nbz, p64 (C64) | tap, t64, wav, csw | crt, prg, p00 |
| c16, vic20, pet, cbm2 | d64; g64 (C16, VIC-20); d80, d82 (PET, CBM-II) | tap, t64 (not CBM-II) | crt, prg |
| cgenie, trs80 | dsk, cgd, td0; dmk, jv1, jv3 | cas, wav, csw | cmd |
| crvision | img, dsk | wav, csw | bin, rom |
| dragon (and CoCo) | vdk, dsk, jvc, hfe, scp, td0 | cas, wav, csw | rom, ccc |
| einstein | dsk | - | - |
| enterprise | img, dsk | tap, tzx, wav, csw | rom |
| fm7, pc88, x1, mz2500, mz80b | d77, d88, 2d, td0 | t77, t88, cmt, tap, mzt | rom (X1) |
| hector | he2, he7, he8, hmd | k7, cin, for | bin |
| jupace, zx81 | dti; lark | tap; p, 81 | ace |
| kc85, galaksija, vg5000, exl100, p2000t, tvc | dsk (TVC) | kcc, tap; gtp; k7; k7; cas; cas | gal, rom |
| lynx, m5, microbee | ldf; dsk; dsk, ss80, ds40, ds80 | tap; cas; tap | rom, bee |
| mc10, microtan, nascom, osi, radio86rk, super80, zx80, pv2000 | - | cas; hex; cas; lod; rk; wav; o, p; wav | nas, rom |
| msx, svi | dsk; imd (SVI) | cas, tsx, tzx, wav | rom |
| mtx | mfloppy, img, dsk | mtx, wav | CompactFlash images, rom |
| mz, sc3000 | qd, dsk; sf7 | mzf, m12, mzt; bit | rom |
| oric | dsk, hfe, scp, ipf, td0 | tap, wav | - |
| pcw | dsk, edsk, ipf, hfe, scp, udi, fdi, td0 | - | - |
| samcoupe | mgt, dsk, sad, sdf, img, td0, sbt | tap, tzx, csw, wav, pzx | hdf |
| sorcerer | dsk, img, hfe, scp and others | wav, csw, tzx | snp, rom |
| thomson, ti99, vtech | fd, sap; dsk; dsk, dvz | k7, k5; wav; cas, cvz | rom, rpk, vz |
| zxspectrum | dsk, udi, fdi, ipf, scp, hfe, trd, scl, mgt, img, opd, d80 | tzx, tap, pzx, csw, wav, cdt | sna, z80, szx, rzx, dck, mdr |

(Shortened; the exact lists are in each core's slot declarations, for example `bbc_micro.cpp:291` and
`zx_spectrum.cpp:515-547`.)

**The extension often does not say what the file is.** `.dsk` is over a dozen formats, `.cas` about ten, `.tap` about
nine and `.k7` about five. `.adf` is Acorn, Archimedes or Amiga; `.d80` is Didaktik or Commodore 8050; `.hdf` is an
Amiga disk or an RS-IDE one.

### 1.6 What I saw when I tried it

I ran the already built `vitrine-cli disk-info` on local images:

| Image | What it said | Right? |
|---|---|---|
| +3 DSK, TR-DOS SCL, SAMDOS, Acorn DFS and ADFS | Correct filing system | yes |
| CoCo RS-DOS `.dsk` | "40 cylinders, 9 sectors of 512, **+3DOS**" | **no** |
| Oric Sedoric `.dsk` | 40 cylinders, 9 of 512, not recognised | **no** |
| Apple `.do` and `.po` | the same | **no** |
| MSX `.dsk` | the same | **no** |
| TRS-80 `.dsk`, Atari `.atr` | the same | **no** |

The cause is the last line of `load_disk_image` in `sector_formats.cpp`: anything unknown is read as a +3 disk. Inside
a machine that does little harm, because the core knows its own formats. In a general tool it would be wrong with
confidence. Fixing this also fixes `disk-info`.

---

## 2. Filing systems

### 2.1 Understood today

- **Listed, with no extraction** (`floppy/analysis/disk_info.cpp`): +3DOS and CPC CP/M (`:101`), Acorn DFS (`:223`),
  ADFS old map (`:307`), TR-DOS (`:354`), SAMDOS, MasterDOS and G+DOS (`:453`), Sorcerer CP/M (`:541`), MDOS (`:645`),
  FD-5 (`:757`), Sharp MRS (`:835`), MZ CP/M (`:967`), Sharp FSMZ (`:1126`). CBM DOS is in `gcr_disk_info.cpp:215`.
- **Listed inside cores:** Atari DOS 2, Deep Thought DOS, VZ DOS, Larken LDOS, Microdrive.
- **Files read:** CP/M, `filesystems/cpm/cpm_volume.h` (used by the CPC's M4).
- **New disks written:** +3DOS (`filesystems/plus3dos/plus3dos.cpp:138`) and a FAT12 ST disc (`st.cpp:98`).
- **Files saved to existing disks:** PET and CBM-II PRGs, through the block map.

### 2.2 The vAmiga code

`src/cores/amiga/vamiga/rvlib/` is MPL-2.0 and already in the notices. It holds:

- `FileSystems/Amiga/`: format, name, make bootable, create, delete, rename, move, copy, make directories, import and
  export folders, and a checker and repairer (`FSDoctor`);
- `FileSystems/CBM/`: the same services for 1541 disks (683, 768 and 802 blocks);
- `Images/` and `Devices/`: ADF, DMS, D64 and HDF images, with block devices, volumes and partitions.

Vitrine already formats FFS disks with it (`cores/amiga/whdload.cpp:447-472`). Its author's own media tool,
RetroVault, appeared in search results as handling ADF and D64; its page was gone when I looked, so I have not checked
it.

Three cautions:

- `FSTypes.h:28-33` marks the international, directory-cache and long-filename variants "not supported".
  International hashing does seem to be handled in `FSObjects.cpp:50`, so test that one. **Refuse to write** to the
  other two.
- The code is generated by `tools/vamiga/vendor_vamiga.py` and compiled into the Amiga library, so it needs its own
  build target. Changes belong in the script, not in the files.
- It handles D64 only, not D71, D81, D80 or D82.

### 2.3 What each system would need

Effort is relative: S is small, M medium, L large, XL a project of its own.

| Filing system | Machines | Read | Safe write | Notes and permitted sources |
|---|---|---|---|---|
| CBM DOS 1541 | C64, C128, VIC-20, C16 | S (exists) | S | Then D71, D81, D80, D82: M |
| AmigaDOS OFS/FFS | Amiga | S (exists) | S to M | See the cautions above |
| CP/M family, +3DOS, AMSDOS | CPC, +3, PCW, Einstein, MTX, Microbee, Sorcerer, MZ, Lynx | S | M | One engine and a table of disk layouts. cpmtools' `diskdefs` is the model |
| FAT12/16 | MSX, ST, Enterprise, TVC, PC, X68000 in part | M | M | One engine covers many machines, so high value |
| TR-DOS | Spectrum clones | S | S | Simple and contiguous. Deleting leaves holes until a "move" |
| G+DOS, SAMDOS, MasterDOS | +D, DISCiPLE, SAM | S | M | Sector map in each directory entry |
| MDOS, Opus | Didaktik, Opus | S to M | M | |
| Acorn DFS | BBC, Electron, Atom | S | S | 31 files, contiguous |
| ADFS old map (S, M, L) | BBC, Electron | S | M | Directory checksums |
| ADFS new map (D, E, F, hard disks) | Archimedes | M to L | L | D is a new directory on the old map |
| Atari DOS 2 and variants | Atari 8-bit | S | M | Variants differ in detail |
| Apple DOS 3.3 | Apple II | S | M | CiderPress sources permitted |
| ProDOS | Apple II, IIGS | M | M | The same |
| HFS | Mac, IIGS | L | L | B-trees |
| RS-DOS, DragonDOS | CoCo, Dragon | S | S to M | MAME has a BSD RS-DOS |
| OS-9 RBF, FLEX | CoCo, Dragon | M | M | MAME's OS-9 module formats and reads |
| TRSDOS, LDOS, NEWDOS | TRS-80, Colour Genie | M | L | Many incompatible variants |
| Sedoric, Oric DOS, Jasmin | Oric | M | M | MAME has a BSD Jasmin |
| TI disk manager | TI-99/4A | S | M | MAME imgtool has a BSD module |
| Thomson DOS | Thomson | S | M | MAME imgtool has a BSD module |
| VZ DOS | Laser/VZ | S | S | MAME has a BSD module |
| Sharp FSMZ, MRS | MZ | S | M | mzdisk, already used |
| Hu-BASIC, N88-BASIC, F-BASIC | X1, PC-88, FM-7 | M | M | Sources not surveyed |
| Human68k | X68000 | M | M | A FAT relative; not checked in detail |
| EOS | Adam | M | M | Not surveyed |
| Larken, Deep Thought | ZX81, Ace | S | M | Low demand |
| Microdrive | Spectrum | S | S | |
| RDB partition table | Amiga hard disks | S to M | M | Partly in vAmiga |
| PFS3, SFS | Amiga hard disks | L | **XL** | See below |
| ISO 9660 and Joliet | CD32, CDTV, PC | S | M (build new) | Read-only by nature |

**PFS3 matters** because the user's own 14 GB image has three PFS3 partitions (backlog 35). The reference source,
[pfs3aio](https://github.com/tonioni/pfs3aio), carries the four-clause BSD licence with its advertising clause (its
`LICENSE` file), which is not compatible with the GPL, so it cannot be ported. There is a neat way round:
[AmiFUSE](https://github.com/reinauer/AmiFUSE) runs the real Amiga filing system on an emulated 68000. Vitrine has an
Amiga, so it could boot a small headless machine with the image attached and copy files through AmigaDOS. That is
slower, but it uses the real filing system. It would also serve SFS.

**PFS3, second look (2026-12-22): Vitrine writes its own.** The user asked whether something compatible exists or whether we
can write one. A licence label is not enough here: what counts is where the code came from.

| Implementation | Label | Origin | Use |
|---|---|---|---|
| [pfs3aio](https://github.com/tonioni/pfs3aio) | BSD-4-Clause | The original | No |
| [libpfs3](https://github.com/metaneutrons/pfs3) (Rust) | LGPL-3.0-or-later | Its formatter says it is ported from pfs3aio's `format.c` | No |
| [AmigaDiskKit](https://github.com/thomas-luebker/AmigaDiskKit) (Swift) | Apache-2.0 | Its headers say ported from pfs3aio, partly through hst-amiga | No |
| [Filesystem-PFS3](https://github.com/Infiltrator-Projects/Filesystem-PFS3) | GPL-3.0 | Keeps pfs3aio's source in its tree; not established what its own code owes to it | Not its code. Its technical reference describes the format in prose, field by field |
| [DiskRepair](https://github.com/ChuckyGang/DiskRepair), [AmiDefrag](https://github.com/ChuckyGang/AmiDefrag) (C) | MIT | Its headers take the *layouts* from pfs3aio; the code reads as its own, about 1,200 lines in DiskRepair | A reference for reading and for rescue; check for copied passages before porting any of it |

The plan: write `docs/` notes of the on-disk format from the prose reference and from what real volumes show, then our own C++ reader
from those notes. **Nobody working on it reads pfs3aio's source**, or the ports of it. Reading comes first: boot block, root block
and extension, anodes (split, indexed and superindex), directories, long names, large files, links, the deleted-files directory. Writing
is a separate, later step, because PFS3 commits by moving its metadata blocks and publishing a new root. The test for both is the
real filing system, run on Vitrine's own Amiga: files it wrote must read back the same here, and volumes written here must
be accepted there. The local 14 GB image carries three PFS3 partitions to test reading with.

Asking Michiel Pelt to drop the advertising clause would also free pfs3aio itself, if the later contributors agreed. Nothing depends on it.
SFS has not had this second look.

---

## 3. What conversions lose

### 3.1 By direction

| From | To | What is lost | Verdict |
|---|---|---|---|
| Any sector image | Another with the same layout | Nothing in the sectors; perhaps comments and labels | Safe |
| Plain DSK, D64, ADF, SSD | Flux or cell format (HFE, G64, WOZ) | Nothing, but gaps and sync are invented | Safe, "re-made" |
| EDSK | Raw sector image | Sector IDs, odd sizes, deleted marks, CRC errors, weak copies, gaps | Safe only if every track is ordinary |
| Flux (SCP, KryoFlux) | HFE, G64 | Extra revolutions, cell timing beyond the format, some weak areas | Usually plays; not an archive |
| Flux | EDSK | Timing, gap contents, data between sectors, tracks that are not sectors | Fails on much protection |
| Flux | Raw sector image | All of the above, and errors | Unprotected disks only |
| STX, IPF, FSD, ATX | Plain image | The protection, which is the reason the format exists | Warn strongly |
| G64, NIB, P64 | D64 | Half-tracks, sync lengths, non-standard GCR, density | Unprotected disks only |
| SCL | TRD | Nothing in the files; free space is invented | Safe |
| TRD | SCL | Deleted files, boot data outside files, any non-file sector | Usually safe |
| TAP | TZX | Nothing | Safe |
| TZX | TAP | Turbo and custom blocks, pauses, tones, loops, text, archive details | Safe only if every block is standard speed |
| TZX, UEF | CSW, WAV | Block structure, names, text | Plays the same; no longer editable |
| WAV | TZX, TAP | Noise, and anything the decoder could not read | Needs checking block by block |
| Tape | Disk | The loader is replaced; may fail | Existing tool; always test |
| Snapshot | Tape or disk | The original loader and media. A snapshot also lacks later levels | Convenient, not preservation |
| CUE/BIN | ISO | Audio tracks, subchannels, raw sector data | Only for a single data track |
| CUE/BIN | CHD | Reversible for ordinary discs; check by extracting | Safe with a check |
| HDF | CHD | Nothing | Safe with a check |
| Files between filing systems | | Load and execute addresses, types, protection bits, dates, long names, text encoding | Keep in a sidecar |

### 3.2 Problems in today's writers

- **Unreadable sectors become zeros.** `mgt_from_flux`, `opd_from_flux` and `trd_from_flux` start with a buffer of
  zeros and copy in the sectors that decode. The D80, D81, D64, JVC and 8-bit Acorn writers start the same way. The Archimedes and ST writers
  refuse instead, which is the better model.
- **`.img` always means MGT's layout.** The Enterprise core works round this with its own 720K writer
  (`enterprise.cpp:145`). Other Enterprise geometries still fall through to the MGT writer (`:924`), so a 40-track
  disk would be saved in the wrong shape. I read this in the code and did not reproduce it.
- **"Write back" is not atomic.** `App::keep_written_media` (`frontend/app.cpp:4884`) makes one `.bak`, then truncates
  the original and writes over it. A crash or full disk at that moment damages the file. The option is off by default.

These are worth fixing whether or not the tool is built.

### 3.3 How the tool should say it

Every conversion makes a **plan** before it writes anything, with one of four results:

1. **Exact.** Converting back gives the same bytes.
2. **Same contents.** All the data is kept; gaps, timing or comments are re-made.
3. **Something is lost.** A list, by track or block: "Track 39: 1 sector with a deliberate CRC error; TRD cannot hold
   this."
4. **Refused.** The target cannot hold the data, or data could not be read.

A lossy conversion needs a deliberate choice (`--allow-loss` on the command line). An unreadable sector is never
silently filled: the user chooses to stop or to fill with a visible pattern, and the report lists each one.
Greaseweazle does this by filling with a `BAD SECTOR` text
([its wiki](https://github.com/keirf/greaseweazle/wiki/Supported-Image-Types)). The existing protection detectors (25
disk schemes, about 38 for tape) can add "this is Speedlock; the copy will probably not load".

After writing, the tool opens the result again and compares it.

---

## 4. Structural changes

### 4.1 The library

```
src/media/            vitrine_media: depends on common and devices, never on cores, host or frontend
  registry/           formats and how they are recognised
  document/           an open medium: the original bytes, the model, edits, undo
  volume/             block devices, partitions
  filesystems/        one folder per filing system
  convert/            plans, loss reports, writers
  view/               text, BASIC, screens, pictures, hex
  create/             blank media
```

The main types, in outline:

- **Format registry.** Each format gives its name, extensions, machines, a probe, a reader, any writer, and what it
  can hold (weak bits, timing, odd sectors, half-tracks). The probe returns a score **and a reason**: "size fits; valid
  RS-DOS directory on track 17".
- **Document.** Keeps the original bytes with the parsed model, so that an unchanged part is saved unchanged.
- **Block device.** Numbered sectors over any disk model, partition or large file, with an error state for each.
- **Filing system.** Probe, list, read, free map and check at first; write, delete, rename, make directory and format
  only where proven.
- **Conversion plan.** As in 3.3.

MAME's filing-system interface has separate `can_format`, `can_read` and `can_write` answers, and
[CiderPress II](https://github.com/fadden/CiderPress2) marks a damaged volume "dubious" and then only reads it. Both
ideas are worth copying.

### 4.2 Identification

Score every candidate from signature, size, geometry and, most of all, whether a valid filing system is found. Add
context: the machine the user chose, or the folder name. When two candidates are close, show both and let the user
choose. A bare size match must never be reported as a certainty.

### 4.3 Getting parsers out of cores

About 40 parsers live in cores. Move them **as each is needed**, into `devices/storage`, with the core calling the
moved code and its tests unchanged. One large move would collide with the worktrees now in progress. Order: MSX, Atari
8-bit, TRS-80, TI, PET with CBM-II (merging the duplicates), Thomson, then the rest.

The library must not depend on `vitrine_cores`, or a small separate program would carry every emulator.

### 4.4 Several disk models

`FluxDisk` (MFM cells), `GcrDisk` (Commodore), the Apple track model, vAmiga's, and sector lists in several cores.
**Do not merge them.** Put a common read view over them: tracks, sectors with their flags, cells where available.
Convert between models only through the planner.

### 4.5 Tapes need a second model

The TZX reader expands loops and jumps and produces pulses, which is right for playing and useless for editing. The
editor needs a document that keeps every block exactly, including unknown ones, so that an untouched file saves
byte for byte. The player's blocks are then made from it.

### 4.6 Safety, undo and backups

- **The opened file is never changed while working.** Edits go to an overlay with an undo journal.
- **Save a copy** is the default. **Save** over the original is explicit: write a temporary file beside it, reopen and
  check it, keep a `.bak`, then rename it into place.
- **Media inside a zip** is saved outside it, as now.
- **A damaged volume opens read-only** until it is checked and repaired, on the working copy.

### 4.7 Large images

`MediaBay` and the ATA device hold whole images in memory. Images of 256 MB and more are already streamed
(`kStreamedMediaBytes`, `host/media/media_files.h:56`), with changes kept in a `.vtd` file. The library should read
through a paged block source from the first day and reuse the `.vtd` overlay for edits. A saved copy of a 14 GB image
needs 14 GB of disk, so for these offer "apply the changes in place" with the journal as the way back.

### 4.8 While a machine is running

- Looking is always safe, on a snapshot of the medium as the machine has it now.
- Editing works on a copy. "Put it in the drive" then ejects and inserts it as an ordinary media change, which a movie
  can record. Changing a disk underneath a running machine would break movies and confuse its DOS.
- An image that another program or machine has open is offered read-only.
- This goes through `host::Session`, which keeps the rule that everything is reachable headlessly.

### 4.9 Untrusted files

A general opener will be given damaged and hostile files. Every parser needs length checks, a limit on unpacked size
(zip, ADZ, DMS, MSA, TD0 and CHD all expand), and tests with cut-short and altered input. Extracted names must be made
safe for Windows and kept inside the chosen folder.

---

## 5. Features

Value and effort: H, M, L. "Stage" refers to section 8.

### View

| Feature | Value | Effort | Stage | Notes |
|---|---|---|---|---|
| Identify, with reasons | H | M | 1 | The foundation |
| Structure: tracks, sectors, blocks, partitions | H | L | 1 | Mostly exists |
| Catalogue with types, sizes, addresses | H | M | 1 | |
| Hex and text of a file, sector or block | H | L | 1 | |
| Tape blocks: headers, speeds, checksums | H | L | 1 | Panel exists |
| Protection found | H | L | 1 | Exists |
| Screens (Spectrum, CPC, C64, MSX...) | H | M | 1 on | Spectrum exists (`render_screen`) |
| BASIC listings | H | M | 1 on | Spectrum exists; one detokeniser per dialect |
| Disk surface map | H | M | 2 | Good, bad, deleted, weak, free, and by file |
| Tape waveform | M | M | 3 | With block edges drawn on it |
| Flux view: timing plot, revolutions | M | M | 5 | |
| Disassembly of a file at its load address | M | M | 4 | Disassemblers exist, in or near cores |
| Amiga IFF, icons, and other pictures | M | M | 4 | [RECOIL](https://sourceforge.net/projects/recoil/) reads hundreds of formats; licence not checked |
| Play music found on a medium | M | M | 4 | Hand over to the jukebox |
| Search for text or bytes | M | L | 2 | |

### Edit

| Feature | Value | Effort | Stage | Notes |
|---|---|---|---|---|
| Add, delete, rename files | H | M each | 2 | By filing system |
| Copy files between images | H | M | 2 | Two panes, or two windows |
| Edit attributes and addresses | M | L | 2 | |
| Recover deleted files | M | M | 5 | |
| Edit sector bytes, with CRC re-made | M | L | 2 | |
| Edit tape: reorder, delete, join, rename, pauses, fix checksums | H | M | 3 | |
| Edit directory order, separators | L | L | 5 | Loved by C64 users |
| Edit disk map by hand | L | M | - | Expert use, easy to misuse |

### Convert, create and batch

| Feature | Value | Effort | Stage | Notes |
|---|---|---|---|---|
| Convert, with a loss report | H | M | 1 | Uses existing writers |
| Extract all files to a folder | H | L | 1 | With a sidecar of attributes |
| Build a disk from a folder | H | M | 2 | |
| TAP, TZX, CDT, UEF writers | H | M | 3 | |
| HFE writer | H | M | 5 | For Gotek users |
| SCP writer | M | M | 5 | |
| WAV output to load a real machine | H | L | 3 | |
| WAV clean-up into blocks | M | L to M | 3 | Decoders exist; needs review tools |
| Tape to disk, snapshot to disk | M | L | 1 | Exist for the Spectrum |
| Blank formatted disks for every machine | H | M | 1 on | Few exist today |
| Blank tape, Quick Disk, Microdrive | M | L | 1 | Mostly exist |
| Blank hard disks, partitioned | M | M | 4 | |
| Batch over a folder, with a report | M | L | 1 (command line), 5 (screen) | |
| CUE/BIN to CHD and back | M | M | 4 | |
| Printed labels and inlays | L | M | - | |

### Check, repair, compare and test

| Feature | Value | Effort | Stage | Notes |
|---|---|---|---|---|
| Verify: CRCs, checksums, filing system | H | M | 2 | |
| Repair filing system | M | M to H | 5 | Working copy only; `FSDoctor` for the Amiga |
| Merge two bad dumps | M | M | 5 | |
| Compare two images: sectors, files, blocks | H | M | 2 | |
| Identify from TOSEC or No-Intro hash lists | M | M | 5 | User supplies the lists |
| Notes and labels | L | L | 5 | |
| **Try it: boot in Vitrine** | H | L | 1 | No separate tool can do this |
| **Test it: boot headlessly, report whether it loaded** | H | M | 2 | The runner exists |

### Real hardware

| Feature | Value | Effort | Stage | Notes |
|---|---|---|---|---|
| Read a real disk with a Greaseweazle | M | M | 6 | Run the user's own `gw` |
| Write a real disk | M | M | 6 | Destructive: confirm, verify |
| Play and record tapes through the sound card | M | M | 6 | |

**What would set it apart** is the last pair in "Check": convert or edit something, then find out at once whether the
machine accepts it.

---

## 6. What others do

| Tool | Does well | Leaves open |
|---|---|---|
| [HxC software](https://github.com/jfdelnero/HxCFloppyEmulator) | Widest floppy conversion, track analysis, and a growing file browser | Floppies only |
| [Greaseweazle](https://github.com/keirf/greaseweazle) | Real disks; clear about which formats need a `--format` | Command line, no files |
| [SAMdisk](https://github.com/simonowen/samdisk) | Careful copying of protected disks | Command line |
| [CiderPress II](https://github.com/fadden/CiderPress2) | The best model for file handling: viewers, partitions, damaged disks, a command line equal to the window | Apple only; the window is for Windows |
| [DirMaster](https://style64.org/dirmaster/documentation) | Commodore viewing, directory art, batch export, recovery, compare | Commodore only; Windows |
| [Disk Image Manager](https://github.com/damieng-zx/DiskImageManager) | Maps, protection, BASIC and screen viewers for Spectrum, CPC and MSX. Closest in spirit | Those machines only |
| [Disc Image Manager](https://github.com/geraldholdsworth/DiscImageManager) | Acorn, Commodore, Amiga and DOS in one, read and write | No flux formats |
| [DiskFlashback](https://robsmith-dev.itch.io/diskflashback) | Images as Windows drive letters; experimental PFS3 | Windows; Amiga, ST and PC |
| [amitools](https://github.com/cnvogelg/amitools) | Amiga disks and hard disks from scripts | Command line |
| [cpmtools](https://www.moria.de/~michael/cpmtools/) | CP/M with a table of disk layouts | Command line |
| [chdman](https://docs.mamedev.org/tools/chdman.html) | The standard for CHD | Command line |
| MAME `imgtool`, `floptool` | Many filing systems | Bare command line |
| [Audiotap and WAV-PRG](https://wav-prg.sourceforge.io/) | Commodore tape clean-up | Commodore only |
| Tapir, ZX-Blockeditor | Editing TZX blocks and checksums ([users recommend both](https://spectrumcomputing.co.uk/forums/viewtopic.php?p=87135)) | Spectrum only |

**I found no single tool that covers tapes, disks, hard disks and CDs across all these machines.** That is from
searches, not a full survey.

### What people ask for

From issue lists and forum threads. This is a sample, and shows the kind of complaint, not how common it is.

- **Wrong identification.** SAMdisk: "800KB raw images may be mis-detected as MGT".
- **Lost or damaged data.** Disc Image Manager has had "Data corruption" and new-map extraction faults. On
  [CPCWiki](https://www.cpcwiki.eu/index.php/ManageDsk) and its forum, users report incomplete exports from ManageDsk.
- **All-or-nothing conversion.** SAMdisk: "Refuses to convert TD0 to raw image when parts I don't want can't be
  converted".
- **Files in use, and read-only files.** CiderPress II has issues for both.
- **Large images.** Disc Image Manager: "Stream the disc image instead of loading the entire file".
- **A command line without a window.** Asked of Disc Image Manager. HxC users ask for several outputs at once.
- **More formats.** P64 for Greaseweazle; DMK for SAMdisk.
- **Created disks that do not work** in emulators or real machines (CiderPress II, Disc Image Manager). The headless
  boot test answers this directly.

---

## 7. Licences

Only GPL-3.0-or-later compatible code may be used. Checked 2026-12-22.

| Source | Licence found | Use |
|---|---|---|
| vAmiga rvlib | MPL-2.0, already vendored | **Yes** |
| [Greaseweazle host tools](https://github.com/keirf/greaseweazle), [disk-utilities](https://github.com/keirf/disk-utilities) | Unlicense (`COPYING`) | **Yes** |
| [SAMdisk](https://github.com/simonowen/samdisk) | MIT | **Yes** |
| [CiderPress II](https://github.com/fadden/CiderPress2) | Apache-2.0 (README) | **Yes**; C#, so port |
| CiderPress 1 | BSD-3-Clause | **Yes**; C++ |
| [Disk Image Manager](https://github.com/damieng-zx/DiskImageManager) | Apache-2.0 | **Yes**; Pascal |
| [Disc Image Manager](https://github.com/geraldholdsworth/DiscImageManager) | GPL-3.0 | **Yes**, as mzdisk; check "or later" |
| [cpmtools](https://www.moria.de/~michael/cpmtools/) | GPL-3.0-or-later (Debian's copyright file) | **Yes** |
| MAME `lib/formats/fs_*` | BSD-3-Clause in every file checked: vtech, fat, jasmin, isis, OS-9, RS-DOS, cbmdos, prodos | **Yes**, file by file |
| MAME `imgtool` modules | BSD-3-Clause: amiga, rsdos, os9, ti99, thomson, vzdos. **`bml3` is GPL-2.0+** | **Yes**, file by file |
| MAME `chdman` | BSD-3-Clause | **Yes**, for writing CHD |
| [HxC](https://github.com/jfdelnero/HxCFloppyEmulator) | GPL-2.0-or-later (`libhxcfe/COPYING_FULL`). Flathub lists "2.0 only"; the project's own file should decide | **Yes**; check each file and its embedded libraries |
| [amitools](https://github.com/cnvogelg/amitools) | GPL-2.0-or-later (`pyproject.toml`) | **Yes**; Python |
| [FloppyDriveBridge](https://github.com/RobSmithDev/FloppyDriveBridge) | "The majority" MPL-2.0 or GPL-2.0-or-later (README) | **Probably**; check each file |
| tzxtools, nibtools | GPL-3.0 (GitHub's label only) | Probably; check headers |
| ADFlib | LGPL-2.1 (GitHub's label; "or later" not checked) | Probably; not needed |
| WAV-PRG | GPLv3 and LGPLv3 (SourceForge's label). Audiotap's own statement not found | Check first |
| **[FluxEngine](https://github.com/davidgiven/fluxengine)** | GPL-2.0 **only** | **No**, and do not read its source |
| **[pfs3aio](https://github.com/tonioni/pfs3aio)** | Four-clause BSD | **No** |
| **WinUAE** | GPL-2.0-only (`docs/licensing.md`) | **No** |
| AppleCommander, mkatr | GPL-2.0, "or later" not checked | Treat as no |
| DiskFlashback | "GPL v2.0" on its page, "or later" not checked | Treat as no |
| libdsk, toolshed, atari-tools | Not established | Do not use until checked |
| Tapir, ZX-Blockeditor, DirMaster | No licence found | Do not use |

Running a separate program the user has installed (`gw`, for example) is a different matter from including its code,
and is acceptable.

For formats, use published specifications: [TZX](https://worldofspectrum.net/features/TZXformat.html) and
[HFE](https://hxc2001.com/download/floppy_drive_emulator/HxC_Floppy_Emulator_HFE_file_format.pdf), among others.

---

## 8. Shape

### 8.1 The choices

| | Inside Vitrine only | Separate program only | Library, with both |
|---|---|---|---|
| Finding it | Easy: start screen and disk panel | Must be found and installed | Both |
| "Try it" and "Test it" | Direct | Has to launch Vitrine | Both |
| Opening a file from Explorer | Starts an emulator | Natural | Both, later |
| Shared code | Tends to tangle with `app.cpp` (5,196 lines) | Clean | Clean, as the library enforces it |
| Headless rule | Needs care | Needs its own command line | Met by the library and `vitrine-cli` |
| Packaging | Nothing new | Another program and `ui/` copy | Nothing new at first |
| Testing | Partly through the window | Unit tests | Unit tests, and headless boots |

### 8.2 Recommendation

**Library first, then the command line and the Vitrine screen, then perhaps a separate program.**

- The library is needed in every case, and makes the last decision cheap to put off.
- Vitrine users meet the need inside Vitrine: "what is on this disk?", "save this file", "make me a blank".
- A separate program helps people who do not want an emulator open, and file associations. Its cost is mostly another
  window shell, installer entry and set of documents. Decide after stage 2, when there is something worth launching.
- A first step towards it is cheap: `vitrine --media <file>` opens Vitrine straight in the workshop.

**The screens.** RmlUi for the workshop, since it is a feature for everyone and must look finished: a tree at the left
(medium, partitions, folders), contents in the middle, details at the right, and actions along the top. The hex,
surface and waveform views need custom drawing, because thousands of RmlUi elements would be slow. Use a texture or
geometry for these. ImGui stays for developer tools. Keep the code in `frontend/media_workshop/`, not in `app.cpp`.

**The command line**, in outline:

```
vitrine-cli media identify <file>              what it is, and why
vitrine-cli media list <file> [path]
vitrine-cli media extract <file> [path] --to <folder>
vitrine-cli media convert <in> <out> [--plan] [--allow-loss]
vitrine-cli media create <format> <out>
vitrine-cli media verify|compare|put|delete ...
```

`--json` on each gives scripts and tests a stable output. The remote and Lua interfaces have only `tape.blocks` and
`tape.seek` for media now, and should gain the same calls.

---

## 9. Plan

Each stage is useful alone. The order puts trust first and risk later.

| Stage | Delivers | Tests | Main risks |
|---|---|---|---|
| **0. Groundwork** | `vitrine_media`; the registry; the +3 fallback removed from identification; zero-filling writers made to report; atomic write-back | Every format's sample identified; each core's tests unchanged | Touches code that open worktrees use |
| **1. See, extract, convert, create** | The command line; the workshop screen; files read from CP/M and +3DOS, CBM DOS, OFS/FFS, FAT12, TR-DOS, DFS and ADFS, G+DOS and SAMDOS; loss reports; blank media; "Try it" | Extracted files compared with other tools; round trips; damaged input | Too many filing systems at once: ship with those that are ready |
| **2. Change disks** | Add, delete, rename and copy between images for D64, OFS/FFS, FAT12, CP/M, TR-DOS and DFS; undo; compare; surface map; "Test it" | **The machine's own DOS** reads, checks and adds to every disk written, headlessly | Data loss |
| **3. Tapes** | Lossless tape document; block editor; TAP, TZX, CDT and UEF writers; WAV output and clean-up | Untouched files save byte for byte; edited tapes load headlessly | TZX's rarer blocks |
| **4. Large media** | Partitions, hard disks, ISO 9660, CHD writing; our own PFS3 reader; more viewers | Images of tens of GB; stopping a write part-way | Size, time, interrupted writes |
| **5. Preservation** | HFE and SCP writers; flux views; repair and dump merging; batch screen; hash lists | Files read by HxC and Greaseweazle; protected titles still load | Subtle timing faults |
| **6. Hardware, and the rest** | Greaseweazle; Apple, Oric, TI, Thomson, TRS-80, CoCo and new-map ADFS writing; perhaps the separate program | Real disks, by hand | Destructive to real disks |

Reading for the remaining filing systems can be added at any time after stage 1. They are small, separate jobs.

**The smallest useful release** is stage 0, plus from stage 1: identify, list, hex, extract, convert with a report,
and blanks, for CP/M and +3DOS, CBM DOS, Amiga and FAT12. That covers the CPC, Spectrum +3, PCW, C64, Amiga, MSX and
ST with four engines, two of which exist.

### Testing in general

- **Identification table:** a sweep over the local TOSEC sets, comparing the answer with the folder's machine. Keep the
  counts so that a change that makes it worse is seen. The media stay local and are never committed.
- **Small committed images**, made by the tool or the machine's own DOS, so that CI needs no copyrighted files.
- **Three rules for writes:** what was added reads back the same; every other file is unchanged; the filing system
  checks clean.
- **Damaged input:** each sample cut short and altered at random.

---

## 10. Risks

| Risk | Likelihood | Answer |
|---|---|---|
| A wrong identification leads to a damaging write | High without care | Write only when the filing system validates; never on size alone |
| Scope grows without end | High | Release by stage; one filing system at a time |
| Moving parsers breaks cores | Medium | Move one at a time, with the core's own tests |
| Clashes with work in progress | High now | Settle the interface first; move parsers after the merges |
| vAmiga code limits | Medium | Refuse variants it marks unsupported; test in a real Workbench |
| PFS3 remains unreadable for a while | Certain until stage 4 | Say so: "PFS3 partition: contents not supported yet" |
| Users expect protected disks to convert | High | Loss report, protection name, and the boot test |

---

## 11. Questions for the user

1. **Saving:** is "save a copy" the right default, with overwriting an explicit choice?
2. **Which machines first?** I suggest the CPC, Spectrum +3, C64, Amiga, MSX and ST.
3. **A separate program:** decide after stage 2, or is it wanted from the start?
4. **PFS3:** how urgent is it, given your own hard disk image? Running it through an emulated Amiga could come sooner
   if so.
5. **Real hardware:** do you have a Greaseweazle, or want support for one?
6. **Timing:** should stage 0 go ahead of the new-machine merges, so that their formats use the registry from the
   start?
7. **The name:** "Media workshop" is a placeholder.

**Answered (2026-12-22):** the suggested machines first, and in time every one; PFS3 by our own code (see 2.3); Greaseweazle support is
wanted (the user has none assembled to test with yet); the tool comes after the session timeline and the new-machine merges; and
**parsers move out of the cores into the shared area**. Saving a copy by default, deciding on a separate program after stage 2 and the
working name stand as proposed.

## 12. Not checked

- No conversion was run. Section 3 comes from reading the code and from what the formats can hold.
- `disk-info` was tried on a small number of images, not a full sweep.
- The Enterprise save fault in 3.2 was read in the code, not reproduced.
- Demand is judged from issue titles and a few threads. I did not read forums in depth.
- Sources for Hu-BASIC, N88-BASIC, F-BASIC, EOS and Human68k were not surveyed.
- Unmerged worktrees were only looked at for the formats they add.
- Licences marked "GitHub's label" or "not checked" need the files read before any code is used.

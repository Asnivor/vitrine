# Floppy

Floppy disks as the drive head sees them, the drives, and the controllers of the Spectrum +3
(uPD765A) and the Beta Disk interface (WD1793). The CPC will share all of it.

| Folder | What | Origin |
|---|---|---|
| `media/` | `FluxDisk` (tracks of MFM cells, written tracks kept apart for savestates; `changes()` counts its changes, so a disk panel re-reads a written disk), `MfmTrack`, the MFM writer/reader, CRC-16, the weak-bit RNG; `mfm_format`: the IBM System-34 track layout, building tracks and decoding their sectors | ported from the author's C# |
| `media/fm_format.*` | FM (single density) on the same 2 µs cells: each bit a clock cell and a data cell, the marks' missing clocks (&C7), building and decoding tracks (the BBC's DFS discs) | new |
| `drives/` | `FloppyDrive` and profiles: EME-150/156 (the 3" drives), a 3.5" drive, a 5.25" drive (the BBC's) | ported from the author's C# |
| `drives/apple/` | Apple's 5.25" and 800K 3.5" drives, and the turning track of flux cells they read | the 3.5" drive's registers from MAME (BSD-3): its README |
| `controllers/upd765/` | the uPD765A | ported from the author's C# |
| `controllers/wd1793/` | the WD1793 | ported from the author's C# |
| `controllers/h17/` | Heath's H-17, for ten hard sectors | new: its README |
| `controllers/mits_dcdd/` | MITS' 88-DCDD, the Altair's, for 32 hard sectors | new: its README |
| `controllers/imsai_fif/` | IMSAI's FIF, which works through descriptors in the computer's memory | new: its README |
| `formats/mits_dsk/`, `formats/imsai_dsk/` | the Altair's and the IMSAI's `.dsk`: sectors alone | new |
| `media/hard_sector_disk.*` | `HardSectorDisk`: a hard-sectored disk's tracks as data bits, for controllers that count holes | new |
| `controllers/i8271/` | the Intel 8271 (the BBC Model B's), from its decapped microcode | beebjit (Chris Evans), GPL-3.0: its README |
| `formats/dsk/` | `.dsk` and extended `.dsk`, with Speedlock's weak sector recreated from a plain dump; `edsk_from_flux` writes a disk back as an extended `.dsk` (IDs, data, weak copies, FDC status bytes) | ported from the author's C# |
| `formats/sector_formats.cpp` | raw sector images, TR-DOS `.trd` and `.scl`, the Didaktik's `.d80`/`.d40` (`flux_from_d80`, geometry from its boot sector; `d80_from_flux`), `.udi`, `.fdi`, and `load_disk_image` (identifies every format below by content); the writers `trd_from_flux`, `mgt_from_flux` and `write_disk_image`, which picks a written disk's format from its name, or the machine's (decision 20) | ported from the author's C# |
| `formats/td0/` | Teledisk `.td0`, plain or with its "advanced" LZHUF compression (MFM tracks; FM is refused) | new: the layout from Dunfield's notes as SAMdisk reads it (MIT), LZHUF from Okumura and Yoshizaki's algorithm |
| `formats/d81/` | The Commodore 1581's D81: 80 tracks of forty 256-byte sectors, as MFM (two sides of ten 512-byte sectors a cylinder) | new: the layout as VICE builds it |
| `formats/sam/` | SAM Coupé images: SAD, SDF and SBT (a bootable file on an MGT disk) | new: the layouts as SimCoupe and SAMdisk read them |
| `formats/acorn/` | the BBC Micro's headerless images, known by name: DFS `.ssd`/`.dsd` (FM, 10 x 256) and ADFS `.adf`/`.adl`/`.ads`/`.adm` (MFM, 16 x 256); FSD sector dumps of protected discs (`.fsd`); `acorn_disc_from_flux` writes a disc back in the same layouts | new; FSD from beebjit's `disc_fsd.c` (GPL-3.0) |
| `formats/ipf/` | SPS IPF: the CAPS records rolled into MFM cells, Fuzzy elements as weak cells | ported from the author's C# |
| `formats/ct_raw/` | SPS CT Raw: revolution 0 as the track, weak cells inferred where the other revolutions disagree (compared between sync marks) | ported from the author's C# |
| `formats/hfe/` | HxC HFE v1, v2 and v3 | ported from the author's C# |
| `formats/mfi/` | MAME's floppy images: where the flux changes on each turn | Vitrine's own, from the format's description in MAME |
| `formats/scp/` | SuperCard Pro flux: the best revolution as the track, counting good MFM, FM or Amiga sectors; weak bytes from revolutions that disagree in sectors failing their CRC | ported from the author's C# |
| `formats/kryoflux/` | KryoFlux stream files (`trackNN.S.raw`), one track each | ported from the author's C# |
| `formats/hxc_stream/` | HxC/Pauline stream files (`trackNN.S.hxcstream`), with their LZ4 blocks | ported from the author's C# |
| `formats/flux/` | the shared software data separator (flux intervals to MFM cells), best-revolution choice across MFM, FM and Amiga sectors, and flux stream sets: a disk's per-track stream files packed into one image | ported from the author's C# |
| `filesystems/plus3dos/` | writing a standard +3 disk (40 x 9 x 512, ids 1-9, one reserved track, 1K blocks) with +3DOS-headed files, as EDSK: for the tape-to-disk tool | new |
| `analysis/` | `detect_disk_protection` (Speedlock, Alkatraz, Paul Owens, Hexagon, Opera Soft, DiscSys and twenty more, for reporting) and `analyse_disk`: each track's sectors (deleted, CRC errors, weak), the usual layout, the +3 boot sector, and the +3DOS, TR-DOS, MGT, Acorn DFS (as `*INFO` shows its files), ADFS or MDOS (the Didaktik) catalogue. Read-only; the disk information panel and `vitrine-cli disk-info` | ported from the author's C# (the detector); new (the rest) |
| `analysis/gcr_disk_info.*` | `gcr_disk_report`: a Commodore GCR disk (D64, G64) as the 1541's DOS reads it: each track's sectors from their headers and data blocks (the checksums checked), half-tracks with data, CBM DOS's BAM and directory, and protection hints (tracks past 35, sector counts the DOS doesn't write, bad checksums, IDs that aren't the BAM's) | new: the block layout from "Inside Commodore DOS" |

The ported parts are the author's own work, from their C# floppy subsystem; the new parts are Vitrine's;
all GPL-3.0-or-later. The 8271 is beebjit's (GPL-3.0, credited in THIRD-PARTY-NOTICES).

**Which machine.** The converters don't care which machine a disk was made for: a CPC-only image
loads and decodes here too. Whether it boots is the core's business.

**Flux stream sets.** A KryoFlux or HxC dump is a file per track and side, so one track file alone
is refused; the whole set is opened as one medium (a zip of its track files) and packed into a
`VITFLUXSET` image, an internal container that is never written to disk.

The disk is modelled at the level of MFM cells, so weak bits, missing or corrupt address marks,
deleted data marks, odd sector sizes and CRC errors behave as on hardware. The uPD765 times
everything that software can observe: seeks against the step rate and the drive's mechanics,
head load, the wait for a sector to come round, bytes at the data rate, overrun, and the result
phase. Its behaviour follows Kevin Thacker's FDC test suites on a real 6128 and Arnold, as the
comments say.

Savestates hold the controller and drive state and the tracks the machine has written, not the
image.

Differences from the C# original: a scan in progress (uPD765) and a write or format in progress (WD1793)
are saved too. The uPD765 polls its drives while idle, as the chip does: a READY line that changes
(the motor coming up or stopping, a disk going in or out) raises the interrupt, and Sense Interrupt
reports it as `&C0`/`&C8 | unit` with the PCN, after any seek end that is waiting (Kevin Thacker's
`fdc_gen` "motor on (wait), sense int, motor off (wait), sense int"). READ DATA with N = 0 transfers DTL
bytes of each sector, as the datasheet says.

The copy-protection detector (`DiskProtection.cs`) is ported in `analysis/disk_protection.*` (39141d8,
2026-10-13: Speedlock, Alkatraz, Hexagon, Paul Owens and the rest), for `disk-info` and the disk panel. Not read: IPF's record and data CRCs, which only flag a damaged file.

## Tests (`tests/`)

MFM round trips, weak sectors, DSK/TRD/SCL conversion, synthetic HFE, SCP, IPF and CT Raw images
(including CT Raw's weak-cell inference and its rejection of a failed alignment), stream file names
and sets, LZ4, and the uPD765 and WD1793 driven as a
polling host drives them: seek, read ID, read, write, format, a missing sector, and a savestate in
the middle of a multi-sector read. `[local]` loads every image in `tests/data/local/disks/` (not
committed); the hidden `[flux-dumps]` test (run it in a Release build) checks real flux dumps in `disks/flux/`: Midnight Resistance's IPF (Speedlock's
oversized deleted sector), Pipe Mania as SCP and HFE, and an Atari ST CT Raw.

`upd765_fdc_tests.cpp`, `upd765_command_set_tests.cpp` and `wd1793_tests.cpp` are ports of the C#
original's controller tests (BizHawk `src/BizHawk.Tests.Emulation.Cores/Floppy/`), with Vitrine's own
additions marked. Kevin Thacker's FDC suites themselves run on the +3 through the hidden
`[fdcsuite]` harness in `src/cores/zxspectrum/tests/fdc_suite_tests.cpp`; see `docs/fdc-suites.md`.

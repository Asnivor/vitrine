# The MGT +D (Plus D) disk and printer interface

Research for adding the +D to the ZX Spectrum core (the user, 2026-10-15). It records what the
interface was, who used it on what, how it works, what Vitrine needs, and the plan. **Built
2026-10-17:** see "Status" below.

## What it was, and who used it

- **Miles Gordon Technology** (Swindon) made the **DISCiPLE** in 1986 (sold by Rockfort Products),
  then the **+D** as its smaller, cheaper successor: steel case, fewer ports (no joystick, network
  or Interface 1 syntax), the same disk format. Reviewed from December 1987 (Crash #47), on sale
  1988; about £50 alone, £129.95 with a 780K 3.5" drive. Your Sinclair Best Buy (#27, March 1988).
- MGT later **sold the +D to Datel Electronics** to fund the SAM Coupé, and Datel sold it on into
  the early 1990s (adverts 1987-1993; a Datel manual of 1990).
- **Drives:** any Shugart (SA400) double-density drive with its own power supply: usually a 3.5"
  80-track double-sided drive (780K), sometimes 5.25", even 3". One or two drives (D1, D2).
- **What it was used for:**
  - the **snapshot button** (NMI, "magic button"): freeze any program and save it to disk (48K in
    97 sectors, 128K in 256), screen dumps to a printer;
  - fast loading: "3.5 seconds for 48K and 10 seconds for 128K" (MGT's own sheet), at a time when
    the +3 was the other way to disks;
  - a printer port for any parallel printer;
  - software made for it: ~90 utilities on Spectrum Computing, Zenobi's adventures (published on
    +D disk), disk magazines (Outlet, 1987-1989; AlchNews), the Format magazine and the
    **INDUG** user group (the Independent DISCiPLE and PLUS D User's Group).
- **Its disk format is the SAM Coupé's** (SAMDOS reads +D disks), so `.mgt` images are shared with
  SAM emulators.

## Which machines

| Machine | The +D | Source |
|---|---|---|
| 48K, Spectrum+ | yes | MGT manual (issue 1, 1987): "ZX Spectrum 48K, ZX Spectrum +" |
| 128K (toastrack), +2 (grey) | yes; set EDIT mode to SCREEN on the 128 | the same manual |
| +2A, +2B, +3 | **yes, with Datel's "Fixer" board** between computer and interface (for Amstrad's changes to the expansion bus); normal in 48 BASIC; in +3 BASIC boot the system disk, then `POKE @4426,16:POKE @4427,92` | Datel's sheet "The Plus D on the +2A and +3" |
| 16K | not in the manual (G+DOS needs the RAM); Fuse allows it | |
| Pentagon and clones | no: they have the Beta Disk | |
| with an Interface 1 | no (the manual: "not compatible with the Interface 1 and the ZX and Alphacom printers") | |

Fuse offers the +D on the 16K, 48K, 128 and +2, not on the +2A/+3. **Vitrine:** the 48K, 128K and
+2 first; the +2A/+3 next, as with the Fixer (the paging is the same; the +3's own drive and the +D
then coexist, on different ports).

## How it works

Sources: the PAL equations (reverse engineered, "The MGT Disciple and Plus D PALS, finally unveiled"
V2.2, 2024), Ramsoft's DISCiPLE/+D Technical Guide, the MGT manual, Fuse's `plusd.c`.

- **Hardware:** a **WD1772** floppy controller (VL1772; Fuse models it as a WD1770, the same chip
  with slower steps), an **8K ROM** (`+D ROM Ver 1.A`), **8K RAM**, one PAL20L8, a 74LS175 control
  latch, a printer latch.
- **Memory, when paged in:** &0000-&1FFF the ROM, &2000-&3FFF the RAM (no swapping, unlike the
  DISCiPLE).
- **Paging in:** an **opcode fetch** at **&0008** (RST 8: errors and hook codes), **&003A** (two
  instructions into the Spectrum's maskable interrupt) or **&0066** (NMI: the snapshot button); or
  an **IN from &E7** (or &E6). **Not at &0000** (the PAL document: the Ramsoft guide is wrong
  there). The PAL document reads as any memory read there, but that can't be the hardware: the 128's
  own reset code reads &0008 as data (the operand of the JR at &0007, some 27,000 times in its delay
  loop), so a +D paged on any read takes the 128 over at power-on, and MGT listed the 128 as working
  with the +D. Vitrine paged on any read until 2026-10-30, and the 128 with a +D crashed at once; it
  now pages on opcode fetches, as Fuse does (test "Plus D: the 128 boots to its menu with a +D").
- **Paging out:** an **OUT to &E7** (or &E6).
- **Reset:** the paging flip-flop is not reset (no RESET logic), the control latch is (its /CLEAR
  is on /RESET). The ROM's code at &0001 is a reset path that is never normally reached.
- **Ports** (A7 not decoded, so each answers on mirrors):

  | Port | IN | OUT |
  |---|---|---|
  | &E3 | WD1772 status | command |
  | &EB | track | track |
  | &F3 | sector | sector |
  | &FB | data | data |
  | &EF | - | control: b0-1 drive (1: D1, 2: D2), b6 printer STROBE, b7 side (b5 "ext select"?) |
  | &E7 | page in | page out |
  | &F7 | b7 printer BUSY | printer data |

- **The interrupt:** paged in at &003A every frame, the ROM initialises itself the first time
  (clears its RAM, takes the printer channel #3), otherwise pages straight out to the key scan.
  RST 38 with the +D already in returns at once.
- **Hook code &32** jumps to DE on the +D (a RET on the DISCiPLE): HiSoft Gens' CAT crashes.
- **G+DOS lives mostly on disk:** the ROM boots, does the snapshot menu and screen dumps, and
  reports "NO G+DOS loaded" for disk commands until **RUN** loads `+SYSTEM` (6.5K) from a **system
  disk** into the +D's RAM, where it stays across a reset. A system disk is made by the **Plus D
  System Tape**: it asks about the drives and printer, formats a disk and writes `+SYSTEM` to it.
  UNI-DOS (SD Software) was a later replacement (a new ROM and disk).
- **Snapshot button:** NMI to &0066; keys 1/2 screen dumps, 3 screen save, 4 48K, 5 128K
  (asks whether the screen changed), CAPS SHIFT with 3-5 for the other drive, X to go back. Disabled
  while a DOS command runs.
- **RZX:** Spectaculator's recordings that start at the interrupt need the &003A paging off (Fuse 1.10:
  `rzx_spectaculator_plusd_compat`). It is off while one plays.
- **Snapshots:** SZX carries the +D in its `PLSD` block, as Fuse writes it: its RAM, paging, control latch and the
  controller's registers. Exported snapshots and recordings are SZX when a +D is fitted, so that G+DOS goes with them.

## Disks

- **Geometry:** 80 tracks, 2 sides, 10 sectors of 512 bytes (numbered 1-10, no interleave), double
  density, 250 kbit/s: 800K, 780K usable.
- **Filesystem:** tracks 0-3 of side 0 hold the directory: 80 entries of 256 bytes (2 a sector).
  An entry: type (0 erased), name (10, space padded), sector count (big endian), first track and
  sector, a 195-byte sector map, type-specific data (210-255). Data sectors hold 510 bytes and the
  next track and sector (0,0 at the end). Side 1's tracks are numbered 128 + n.
- **Image formats** (Fuse's `disk.c`; SimCoupé's notes):
  - `.mgt`: a raw dump in **cylinder order** (track 0 side 0, track 0 side 1, track 1 side 0...),
    819,200 bytes; smaller sizes mean other geometries (1x80, 1x40, 18x256);
  - `.img`: the same, **side 0 first, then side 1**;
  - `.sad` (SAM, a 22-byte header and another order) and EDSK can hold it too.

## Licence and firmware

- **The ROM:** copyright **Datel**, which bought the rights. In August 2000 Datel's MD gave
  permission for the DISCiPLE and +D ROMs to be distributed free of charge; Datel later clarified
  that anyone may, but they "would prefer that they be informed before anyone does so"
  (Philip Kendall's page, shadowmagic.org.uk/spectrum/datel.html). Fuse ships `plusd.rom`.
  The ROM: 8,192 bytes, SHA-1 `6b841dc5797ef7eb219ad455cd1e434ca3b9d30d` ("+D ROM Ver 1.A").
  **To decide:** ship it in `firmware/zxspectrum/` with the permission recorded (and tell Datel,
  as they ask), or have the user supply it.
- **The system tape and disks** (`+SYSTEM`) are not covered by that permission: users bring their
  own (TOSEC has them).
- **The PAL equations** are Bruce Gordon's copyright: read for behaviour only.
- **Fuse** (`plusd.c`, `wd_fdc.c`, GPL-2.0-or-later) can be ported with attribution, as before.

## Test media (TOSEC, September 2023)

- **Plus D System Tape** v1.0, v2, v2a (MGT and Datel, 1988): to make system disks.
- **Games:** 238 `.mgt` disks, most of them Zenobi adventures.
- **Magazines:** 146, among them Outlet issues 1-27 (1987-1989).
- **Applications:** Plus D Disc Manager, Plus D Hacker (INDUG), Tape-Snap, HiSoft compilers on
  disk, Format's utility discs.

## Plan

1. **WD1772:** the existing WD1793 (`devices/storage/floppy/controllers/wd1793`) as a family: the
   1772's step rates (6, 12, 2, 3 ms), motor on with spin-up (no head load, no ready line), its
   command flags; the Beta keeps its 1793. Unit tests.
2. **Images:** `.mgt` and `.img` read and written (writes go back to the file, as the +3's do), and
   a blank formatted image, for the system tape to make a system disk on.
3. **The interface** (`devices/storage/floppy/interfaces/plusd/`): the paging (reads at
   &0008/&003A/&0066, ports &E6/&E7), the ROM and RAM overlay, the control latch (cleared on reset,
   the paging not), the ports, a printer that is never busy.
4. **The core:** a sync setting "Disk interface: None / +D" on the 48K, 128K and +2 (then +2A/+3);
   two drives (D1, D2, 3.5" by default, the 3.5" drive sounds; D2's media slot since 2026-10-30, after the others); a "Snapshot button" control (NMI);
   the firmware declared; the state (RAM, paging, latch, FDC); the Spectaculator RZX rule.
5. **Tests:** boot the system tape, make a system disk, RUN it, SAVE and LOAD, the snapshot button
   (save a 48K and a 128K snapshot and load them back); a Zenobi adventure from disk.
6. **The DISCiPLE** on the same parts ([disciple.md](disciple.md)): its own paging, ports and boot
   flip-flop over the shared WD1772, images and overlay; "Disk interface: None / +D / DISCiPLE".
7. **Later:** the disk panel's report for the MGT filesystem; UNI-DOS (both done, see Status).

## Status (2026-10-17)

**Built:**
- **The WD1772** (`devices/storage/floppy/controllers/wd1772`), written from the datasheet. 20 unit
  tests, including MGT images read through it.
- **MGT images:** `.mgt` and `.img` (`flux_from_mgt`, `mgt_from_flux`).
- **The +D and the DISCiPLE** as `cores/zxspectrum/hardware/mgt_interfaces.*`:
  - "Disk interface: None / +D / DISCiPLE" on the 48K, 128K and +2;
  - the firmware declared (`zx.plusd`, `zx.disciple`);
  - drive D1, the Snapshot button, the drive sounds, the disk panel.

**Working** (local tests, `cores/zxspectrum/tests/mgt_interface_tests.cpp`):
- a +D boots G+DOS from disk with RUN (the Plus D Disc Manager);
- a DISCiPLE loads GDOS 3d from its system tape.

**Found on the way:**
- **Force Interrupt starts the WD1772's motor.** The datasheet doesn't say so, but Fuse's wd_fdc
  does it for the 1770/1772. The +D's ROM sends &D0 at RUN and then waits for index pulses, so
  without it every boot said "CHECK DISC".
- **The local Plus D System Tape TZX** ("Emulated By Vax - 2001") can't be walked through. Its
  CONFIG3_C (60 bytes for 49000) is turbo blocks of &FF only, so `USR 49000` after the title runs
  filler and stops BASIC with interrupts off.
  - Its block 9 is also marginal: the edge after block 8's 1 ms pause reaches the ROM loader two
    passes before it times out. So it loads, or not, depending on where in the frame that falls;
    loader acceleration moves it.
  - Backlog 14, **done 2026-10-30:** TOSEC's September 2023 set has good dumps ("Plus D System Tape v2a", MGT's
    and Datel's): CONFIG3_C intact, and the utility starts ("G+DOS Version 2a Loaded"). The old local file is
    that set's "MGT Plus D - System Tape (1988)", the same bad dump. The TZX pause question (block 9's
    marginal timing) doesn't arise with v2a.
  - The Disc Manager disk has the same utility intact.

**Still to do (plan items 5 and 7):**
- ~~make a system disk and RUN it~~ **done 2026-10-30:** the v2a system tape's utility, every question at its default, formats a blank disk and saves SYSTEM and itself; after a reset, RUN boots "©Miles Gordon Technology G+DOS2a" from it ("O.K. G+DOS", ERR_NR &14; a blank disk gives &07). Test "Plus D: a system disk made from the system tape boots with RUN, then SAVE, LOAD and a snapshot" (`[.slow]`: 8 minutes in debug, 90 s in release, the tape at its own speed);
- ~~SAVE and LOAD~~ **done 2026-10-30** (the same test): `SAVE d1"scr" CODE 16384,4096` then `LOAD d1"scr" CODE 32768` gives the bytes back, both "0 OK". A SAVE from `$0000-$1FFF` saves the +D's own ROM and RAM, paged in while G+DOS runs, as on the hardware;
- the Snapshot button: **48K done 2026-10-30** (the same slow test, now "... then SAVE, LOAD and a snapshot"): BORDER 2, the button, 4; the disk gains "Snap" and a letter ("48K snapshot"); after a reset and RUN, `LOAD p<n>` (its number in the catalogue: by name, "Snap C" is an invalid file name) brings the machine back, BORDCR with it. **128K done 2026-10-30:** "Plus D: a 128K snapshot from the snapshot button, loaded back on a 128" (`[.slow]`, 70 s in release): the system tape from the 128's Tape Loader, the system disk made with its questions answered as they come, then in 128 BASIC (words typed letter by letter, an ENTER first to clear the last report) `run`, `border 2`, the button, 5 and N (the screen unchanged); after a reset, `run` and `load p<n>` bring it back ("128K snapshot" in the catalogue);
- ~~a Zenobi adventure~~ **done 2026-11-01:** "Plus D: a Zenobi adventure loads from its disk" (TOSEC's Agatha's Folly,
  1989, local in `tests/data/local/mgt/tosec2023/games`). Its disk holds a BASIC loader and two 48K snapshots, no
  G+DOS: G+DOS boots from the Disc Manager disk (a copy with its AUTO files renamed, as G+DOS runs the first file
  whose name starts "auto", AUTOLOADER as readily as AUTOMANAGE; with none it stops at "O.K. G+DOS", ERR_NR &14),
  the game's disk goes in, `LOAD p1` runs the loader, 1 picks part one, and the title screen and Folly1 load: the
  game waits at its prompt with 40,951 of the 40,960 bytes from `$6000` as the snapshot holds them;
- ~~the disk panel's MGT catalogue~~ **done** (5326cdd, 2026-10-17, checked 2026-11-01): the disk panel and
  `vitrine-cli disk-info` list a G+DOS disk's files, with each one's type, length and start (the Disc Manager disk:
  "+SYS 2a", CODE 8192,6656, and seventeen more), and its free space, for both of the +D's or DISCiPLE's drives;
- ~~UNI-DOS~~ **done 2026-11-01:** S.D. Software's UNI-DOS (Stephen Warr, 1990), a DOS with subdirectories,
  came as a replacement ROM and a disk. The Disk interface setting's "MGT +D with UNI-DOS" and "MGT DISCiPLE with
  UNI-DOS" fit its ROMs (firmware `zx.plusd.unidos` and `zx.disciple.unidos`, TOSEC's dumps, local only); the
  hardware is the same. RUN boots UNI-DOS from TOSEC's disk (an .img) on both: "MGT Plus D / Uni-DOS, version 1",
  then "O.K. Uni-DOS, 0:1" (test "Plus D and DISCiPLE: UNI-DOS boots from its disk"). Its ROM sends a Read
  Address straight after the Force Interrupt that starts the motor, while the drive is still coming up to speed;
  the WD1772 left such a search waiting for ever, so it gave "Check disc in drive". It now reads the IDs once the
  disk is up to speed. The disk panel and `disk-info` read UNI-DOS's directory: G+DOS's entries with bit 7 hidden
  and bit 6 protected, and type 12 a subdirectory (filesystem "UNI-DOS"). G+DOS's and GDOS's ROMs won't boot
  the disk: they look for their own system files.

**Memory domains (2026-11-01):** the interface's own ROM and RAM are the domains "+D ROM" and "+D RAM" (or
"DISCiPLE ROM" and "DISCiPLE RAM"), 8K each, for the hex editor, Lua and the remote API: G+DOS and GDOS run from
the RAM once loaded, where the system bus shows them only while the interface is paged in.

**The printer port (2026-11-01):** what the +D or DISCiPLE prints goes to a file, through the shared
`emu::Printer` service (the GUI's `userdata/printer/zxspectrum-<date>-<time>.prn`, `vitrine-cli run --printer FILE`).
The port reads never busy, as before, so a printer is always there: no setting. G+DOS 2a's print routine (ROM &15E4)
waits for BUSY to clear, puts the byte on &F7 and pulses STROBE (bit 6 of &EF) high then low, so the byte is taken as
STROBE rises; the boot's write of 0 to &EF strobes nothing. The DISCiPLE (&FB, bit 6 of &1F) follows the same
rule. Its print routine is in GDOS 3d (loaded from tape), and it waits on BUSY in bit 6 of an &1F read, high when
ready (`IN A,(&1F) : BIT 6,A : JR Z`, as Fuse reads it): &1F, shared with the DISCiPLE's Kempston joystick port,
had read the machine's Kempston lines with bit 6 low, so GDOS waited for ever on LPRINT. With a DISCiPLE fitted
(and not inhibited) &1F now reads the joystick with bit 6 set. Tested: that sequence, run from BASIC, prints "HI"
on the +D; and the slow system-disk tests type `LPRINT "hi"` once G+DOS or GDOS has booted, and "hi" is printed
on both (2026-11-01).

## Sources

- Ramsoft, "DISCiPLE / +D Technical Guide" (k1.spdns.de, DiSCiPLE & Plus D folder)
- "The MGT Disciple and Plus D PALS, finally unveiled" V2.2 (2024), Spectrum Computing entry 1000117
- MGT, PLUS D manual issue 1 (1987); MGT, "The PLUS D Information"
- Datel, "The Plus D on the +2A and +3"
- Spectrum Computing entry 1000246 (MGT Plus D); Wikipedia, "+D"
- Philip Kendall, "The Spectrum ROMs collection: Datel" (the permission)
- Fuse: `peripherals/disk/plusd.c`, `wd_fdc.c`, `disk.c`, `machines/machines_periph.c`, `z80_ops.c`
- SimCoupé's format notes (MGT, SAD)

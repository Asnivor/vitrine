<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp MZ

The MZ-800 and MZ-1500 now boot their own monitors. See
[the extended models](#mz-800-and-mz-1500) for Quick Disk, graphics,
firmware and compatibility. The [B series](mz80b.md) has its own core.

The `mz` core runs the original MZ-700, MZ-80K and MZ-80A monitors. Both MZ-700 ROM sets boot.
Sharp S-BASIC 1Z-013B runs from cassette. Man-Hunt starts from the monitor and Ace Racer runs
under BASIC. The MZ-1E05 floppy interface is built for the MZ-700 and the MZ-80FD for the MZ-80K:
the MZ-1E05 ROM boots FSMZ disks, reads, writes and formats through the shared WD1772, and its
disks and the MZ-800's CP/M and MRS disks catalogue in `vitrine-cli disk-info`; the MZ-80FD
boots a 128-byte FM sector disk through its ROM. No MZ-700 or MZ-80K disk software survives
locally: the MZ-800 Disk BASIC loads through the MZ-1E05 ROM but needs MZ-800 hardware. The two
joystick connections are provisional. See [work log](mz-progress.md) for the monitor/cassette
build history and [disk work log](disk-mz-progress.md) for the floppy work.

## Starting a tape

The computer starts at a star prompt. BASIC is a cassette program.

1. Select the machine with the `model` sync setting. The choices are `MZ-700` (default, Europe),
   `MZ-700J` (Japan), `MZ-80K`, `MZ-80A`, `MZ-800` and `MZ-1500`.
2. Insert an MZF or M12 file, or a WAV or CSW recording. Type `L` and press CR. The MZ-80K
   SP-1002 monitor takes the full word `LOAD`, as its table at &0196 shows.
3. Press **Play Tape** when the monitor asks. The machine stops and restarts the motor between
   header and data. A machine-code cassette such as Man-Hunt supplies its own entry address.
4. For a BASIC game, first load Sharp's BASIC Interpreter 1Z-013B on the MZ-700. At Ready,
   insert the game, enter `LOAD`, press **Play Tape** and wait for Ready again. Enter `RUN`.

Return operates CR. Escape is BREAK, Tab is ALPHA and Left Alt is GRAPH. Use Shift with the colon
key (PC apostrophe) to type the multiplication sign in `PRINT 6*7`. The on-screen keyboard uses
the MZ-700 layout from the Owner's Manual p.117, the K's graphics grid or the A's numeric pad.
Power and Reset are separate controls.

## Hardware

| Address | MZ-700 at reset | MZ-80K and MZ-80A |
|---|---|---|
| 0000–0FFF | Monitor reads, writes reach underlying RAM | Monitor ROM |
| 1000–CFFF | RAM | 48 KiB RAM |
| D000–D7FF | Display codes | Monochrome display codes (1 KiB, repeated, on the K) |
| D800–DFFF | Attributes | The K's display codes again; unmapped on the A |
| E000–E003 | 8255 PPI | Same |
| E004–E007 | 8253 timer | Same |
| E008–E00B | Tempo, horizontal blank and joystick inputs, sound gate output | Tempo and sound gate |

On the 700 the peripheral decode repeats every 16 bytes through FFFF. OUT E0 selects low RAM,
E2 restores the monitor, E1 selects upper RAM from D000 and E3 restores the display and peripherals.
E4 restores reset mapping. E5 inhibits upper accesses until E6 restores the previous mapping.
The service manual gives the bank table on p.7.

The colour system clocks the Z80 at 17,734,470 / 5 Hz. The CRT takes 568 dots per line and
312 lines per field at half the crystal frequency. The resulting 50.036 Hz gives 11.9913 seconds
for 600 frames. The CPU waits on a display memory request during the active picture. The K and A
use 2 MHz and a 60 Hz field. All models display 40 × 25 cells of 8 × 8 dots on a bordered 4:3
screen. The CRT buffer has two rows per scanline. The 700 shifts CG bit 0 first, the K and A
bit 7 first. The 700 uses attribute bits 6–4 and 2–0 for foreground and background in GRB order.
Bit 7 selects the other half of the character ROM.

The K has 1 KiB of picture memory (two 2114s), which its decoder repeats up to DFFF, and its devices repeat
every 32 bytes up to EFFF (service manual, circuit diagrams 4 and 6 of the CPU board). The A has 2 KiB and throws its switches by reads (Owner's Manual, Table 3.1):

| Address read | What it does on the MZ-80A |
|---|---|
| E00C, E010 | Exchange the monitor at 0000–0FFF with the RAM at C000–CFFF, and put them back |
| E014, E015 | Normal and reversed picture |
| E200–E2FF | The picture starts at the low byte × 8 in its memory, and wraps at 2 KiB |

Bit 2 of the A's port C lets the timer interrupt, as on the 700, and bit 7 of E008 is the horizontal
blank.

PA0–3 strobe a keyboard row, PB reads active-low contacts. PA7 releases the 556 cursor oscillator.
PC7–4 report vertical blank, cursor, cassette data and motor. PC3 pulses the motor flip-flop,
PC2 enables the 700 clock interrupt, PC1 writes tape data. The 8253 cascades OUT1 into CLK2,
with OUT2 driving the interrupt. Counter 0 drives the band-limited speaker through the gate
controlled by E008 bit 0. The K and A divide OUT0 by two. The 700 uses PAL LOAD (crystal / 16,
service manual pp.5 and 31), consistent with BASIC's &04EC divisor for 880 Hz. The 895 kHz
figure on p.14 differs.

## Cassettes and states

Each 128-byte header and its payload become separate pulse blocks. Each has a leader, tape mark,
two copies and a big-endian count of one bits. The ROM samples PC5. The `accelerate` sync setting
defaults on. For MZF and M12 it intercepts the mark search after the motor check at &04EC
(&04E3 on SA-1510) and rejoins the monitor's success path. BASIC copies a reader into low RAM.
Its two conditional calls at &0A8C are checked before accelerating them. WAV and CSW always use
the original reader. The shared deck also offers rewind, block selection and CSW recording.

The state includes CPU, timer byte phases, PPI, oscillator phases, banks, RAM, video, CRT, synth,
media identity and deck position. Debug services expose RAM, VRAM, monitor ROM and the System Bus,
Z80 registers, disassembly, tracing and execution, step, I/O write and memory watchpoints.

## Floppy disks

### MZ-1E05 (MZ-700)

Select `MZ-1E05` in the `floppy` sync setting. The 4K interface ROM is mapped at F000–FFFF while
the display bank is enabled; the monitor's `F` command checks `(F000)` and jumps to it (1Z-013A at
&00FF). The ROM is a bootstrap only: it reads drive 0, sector address 0 (cylinder 0, head 0,
sector 1), checks the inverted-bus FSMZ `IPLPRO` boot header, prints `IPL IS LOADING` and the
name, then loads the boot file to its load address (or moves a `fstrt = fexec = 0` file from 1200
to 0000 after selecting low RAM) and jumps to its exec address.

The controller is a Fujitsu MB8876 (a WD1791-like FDC) at ports D8–DB with its data bus
inverted between the Z80 and the chip: the ROM complements every register write and status read,
but sector bytes cross the bus with the complement the disk stores, so the FSMZ image is written
inverted. `Wd1772::set_1791` adds the 1791's IBM sector lengths, 1770 step rates, external motors
and drive READY in status bit 7; `set_inverted_bus` complements every register transfer. Ports
DC and DD are latches: DC bit 7 runs the motor and bits 0–1 select the drive (0 or 1), and DD bit
0 selects the head (the ROM writes CPL(head): head 0 = &FF selects the flux side the sample DSK
images store as side 1, whose sector IDs have H = 0; head 1 = &FE selects side 0). Two 5.25"
drives hold FluxDisk images; 50 Hz CLI checks show the drive motor and light, head steps, and
disk writes survive a reset, come out through `MediaBay::written` as an Extended DSK and go into
savestates.

Formats are read off the flux by `devices/storage/floppy/analysis/disk_info.cpp`, ported in
behaviour from michalhucik's mzdisk:
- **FSMZ** (Disk BASIC): 16 × 256-byte blocks a track, all sectors inverted on disk. Block 0 is
  the IPLPRO header, block 15 DINFO (volume, farea, used, total, allocation bitmap), blocks 16–23
  the directory (32-byte entries, first reserved, name ended by CR, type, locked, size, start,
  exec, first block). Block *b* maps to logical track *b* >> 4: cylinder = logical >> 1, head =
  logical & 1 (flux side = head ^ 1), sector = (b & 15) + 1. `disk-info` lists the catalogue and
  free space (170K on the MZ-800 BASIC sample).
- **MZ CP/M 2.x** (SD and HD): logical track 1 is the 16 × 256-byte boot track; four logical
  tracks are reserved and the CP/M data area is 9 or 18 × 512-byte sectors a track. SD uses 36
  128-byte records a track and 2K blocks, HD 72 records and 4K blocks; directory blocks 0 and 1
  hold 128 entries, extent/rc give the size, and 16-bit allocation words (DSM 350) give free
  space. `disk-info` lists the MZ-800 CP/M 4.1 and Martin 1.44M catalogues (the Lemmings sample's
  directory is not a readable CP/M directory, so its catalogue is empty).
- **MRS** (TRIPS FAT file system): same boot/data geometry; 512-byte blocks from track 0, FAT at
  block 36 (&FA, with the original layout's third FAT sector marked &FD and compensated), directory
  after it, both stored inverted; the 32-byte directory entries give name, extension, file id and
  block count. A synthetic MRS disk is tested; no real MRS image is local.

### MZ-80FD (MZ-80K)

Select `MZ-80FD` in the `floppy` sync setting. The 1K ROM is mapped at F000–F3FF; the MZ-80K
monitor's `FD` command checks `(F000)` and calls it (&0177 of SP-1002). The ROM prompts
`BOOT DRIVE ?`, accepts 1–4, loads 14 × 128-byte sectors (1792 bytes) to &9800 and jumps there
when the first byte is a `JP` (&C3). Disks are 70 tracks (35 cylinders × 2 sides) of 16 × 128-byte
FM sectors; a raw image is 143,360 bytes (140K), inserted as `.dsk`. The ROM's ports F8–FB are
modelled from its access pattern: F8 selects the drive in the high address bits (read), F9 holds
the track (write, with side in bit 7) and its read returns DRQ bit 0 / ready bit 1 / index bit 2,
FA is the command/result port (&70 reads a track's sectors from the sector register onward, with
a result nibble for error codes), and FB streams data bytes. Only the boot read path (command
&70) is modelled; no real MZ-80FD image or DOS survives, so write/format commands are not
implemented. Two 5.25" drive slots are offered.

## Firmware

Supply the appropriate monitor and character ROM from a local dump. The names below identify
the test set under `tests/data/local/firmware/mz`. Resolution uses SHA-1. The Japanese K font,
alternative K monitors and the MZ-1E14 Quick Disk ROM are catalogued for
identification only; the MZ-1E05, MZ-80FD and monitor/character ROMs are used.

| Dump | Description | SHA-1 |
|---|---|---|
| mz700_1z-013a.rom | MZ-700 monitor ROM (1Z-013A) | `ef8f7399e86c1dc638a5cb83efdb73369c2b5735` |
| mz700_mz700fon.int | MZ-700 character ROM (Europe) | `5128ad179a702f8e0bd9910a58bad8fbe4c20167` |
| mz700j_1z-009b.rom | MZ-700 monitor ROM (1Z-009B) | `7b10d7965c541393e33a265bcf71a00314d2db7a` |
| mz700j_mz700fon.jpn | MZ-700 character ROM (Japan) | `bd2cc750f2d2f63e50a59786668509e81a276e32` |
| mz80kj_sp1002.rom | MZ-80K monitor ROM (SP-1002) | `518ffbe2333582ab36e6d76d1e03879a246ffa1c` |
| mz80k_80kcg.rom | MZ-80K character ROM (Europe) | `6d4d120bd0e3a8c781c581e3c379a39db610a4d2` |
| mz80kj_mz80k.jpn | MZ-80K character ROM (Japan) | `7058e565f338f5ec2bba85c19c9671e5c4fe258e` |
| mz80a_sa1510.rom | MZ-80A monitor ROM (SA-1510) | `3c2180c52fc470131ba668a6c16e77656adeccf8` |
| mz80a_mz80acg.rom | MZ-80A character ROM | `e8aefbdb48a63e5f96692af868c353ca7e1bfcd2` |
| mz80k_80ktc.rom | MZ-80K monitor ROM (TC) | `2bbeff916c2fa8991e718070ca4195beb45e0848` |
| mz80k_80kv44.rom | MZ-80K monitor ROM (V4.4) | `718904c011dfcfcfabbb7dbdaaa35b9f3ac41baf` |
| mz80kj_mz80kfdif.rom | MZ-80K floppy interface ROM (MZ-80FD) | `1f60027e8739313962a37edbf98172df7062df49` |
| mz1e05_disk_interface.rom | MZ-700 floppy interface ROM (MZ-1E05) | `8e9ba9ae25b1e527857862656f626fcf2d015401` |

## MZ-800 and MZ-1500

Choose the model before inserting software. Both IPLs accept **C** for
cassette and **M** for the resident MZ-700-compatible monitor. Press
Play Tape after C. A bootable Quick Disk in slot 1 can start at power-on.
In the CLI the cassette is slot 0. For example, use
`--sync model=MZ-800 --media 0=program.mzf`.

* MZ-1500 runs at 3.579545 MHz, 59.92 Hz (228 clocks a line, 262 lines). It uses the Japanese font and KANA key (the on-screen keyboard leaves out the caps' kana, which the interface's font lacks). The 9Z-502M dump contains
  1Z-009B at 0000–0FFF followed by the 6 KiB IPL and disk code for
  E800–FFFF. Flappy boots from Flappy_A.mzq. Insert Flappy_B.mzq
  when asked and press Space. TOSEC Ascend starts from cassette.
* MZ-800 runs at 3.546875 MHz, 50 Hz. Set `mz700_mode` for older
  software. The IPL tests this rear switch on CE bit 1 before jumping
  to the loaded program. Sharp 9Z-504M is the default. The alternatives
  in `monitor800` are full 16 KiB Willy monitors with fonts, as listed
  by MAME's ROM_SYSTEM_BIOS. The Sharp image has 1Z-013B at 0000,
  character data at ROM offset 1000 and extended firmware at 2000.
  The reset jump goes to E800. The IPL copies the font to writable
  character memory using IN E0 and IN E1 at E8A9–E8B6.
* Both models support MZF, M12, MZT, WAV and CSW. To save from
  MZ-700 BASIC insert a blank cassette, enter `SAVE "T"`, press
  Record Tape and stop the deck after BASIC has finished. Save the
  resulting CSW to keep it. For Quick Disk the shared Mitsumi drive
  reads QD, QDF and MZQ. QD and QDF retain their formats. MZQ writes
  export as QDF. Swapping a disk keeps its modified spiral in the queue.

### Extended memory and ports

The MZ-700 map above still applies in text mode, with extended firmware
above the I/O registers. On the MZ-1500, OUT E5 with 1, 2 or 3 selects
an 8 KiB programmable character plane at D000–EFFF. OUT E5 with 0 opens the character
generator ROM at D000–DFFF. OUT E6 returns to the previous mapping. The
second halves of the text and attribute pages contain tile codes: the
attribute has bits 8 and 9 of the tile number in bits 6 and 7 and shows
the tile in bit 3. PCG shifts the high bit first, opposite to the text
ROM. Port F0 bit 0 shows the tiles and bit 1 puts them in front of the
text. A tile's colour 0 is transparent. On the MZ-800, IN E0 enables character ROM
at 1000 and either character RAM at C000 in text mode or bitmap RAM
at 8000 in graphics mode. IN E1 restores RAM. The bitmap window
ends at 9FFF or BFFF depending on horizontal resolution. In graphics
mode D000 is work RAM.

| Port | Function |
|---|---|
| CC, CD on 800 | GDG write and read format. Plane select, logical operations, replace, masked paint and colour search. |
| CE on 800 | Display mode and status. Bit 3 selects text. Bit 2 selects 640 dots, bit 1 combines both frames for greater depth and bit 0 selects the displayed frame. |
| CF on 800 | Scroll and border registers selected by the high byte of the port. |
| D0–D7 on 800 | 8255 and 8253 alongside the memory-mapped interface. The MZ-1500 has them in memory only; its BASIC looks for an RS-232C board at D0–D3. |
| E9 on 1500 | Write both SN76489s. |
| EA, EB on 1500 | MZ-1R18 RAM file (`ram_file`), 64 KiB. EB sets the address, its high byte from the port's. EA reads or writes and moves on. |
| F0–F1 reads | Independent active-low joystick inputs, directions and two triggers. |
| F0 writes on 800 | Four palette entries or palette bank. |
| F0–F1 writes on 1500 | PCG priority and eight-entry palette. |
| F2–F3 | SN76489 stereo pair on 1500, F2 only on 800. The PIT speaker feeds both channels on the 800 and the left one, with the first SN76489, on the 1500. |
| F4–F7 | Quick Disk SIO A/B data and A/B control. The monitor contains its own driver. |
| FC–FF | Z80 PIO control A/B, then data A/B. Printer stub and blanking interrupts. |

The GDG has four 8 KiB pages. At 320 dots it displays two four-colour
frames or a single 16-colour frame. At 640 dots it displays two
two-colour frames or one four-colour frame. All modes have 200 lines.
The PIO's PA4 clocks the 1Z-016A startup tune and PA5 wakes Uridium
from HALT. On the MZ-1500 those two pins are the 8253's OUT0 and OUT2,
and its BASIC times music with them. The shared PIO's external input method drives channel B,
so the adapter exchanges channels for this wiring.

### Additional firmware

| Dump | Description | SHA-1 |
|---|---|---|
| mz1500_9z-502m.rom | 9Z-502M | `c2ad8af2ef00db32afde54d5741b07de5d4da16a` |
| mz1500_mz700fon.jpn | Same as mz.700jcg | `bd2cc750f2d2f63e50a59786668509e81a276e32` |
| mz800_mz800.rom | 9Z-504M | `950ce4b51429916f8036e41ba6130fac149b36e4` |
| mz800_800willy_en.rom | Willy English | `84a0316a3a52e6ad5c9d0f1c7365fca06f069566` |
| mz800_800willy_ge.rom | Willy German | `68d988c816b644b4e52d2474a9159311d47c3790` |
| mz800_800willy_jap.rom | Willy Japanese | `02647816cc33ba2162f84997974f7fe3bab1323a` |
| mz1e14_quick_disk.rom | Separate 700 interface, identification only | `480abdb2c36def1c9ae50ae95e70a6b8d91b2575` |

### Checks and remaining work

MZ-800 BASIC 1Z-016A printed 42 in graphics mode. MZ-700 BASIC
1Z-013B printed 42 and passed SAVE, NEW, LOAD and RUN on both machines.
The 600-frame stereo WAVs contained 576000 samples per channel on the
800.
`[mz1500]` checks the MZ-1500's frame rate, tile bank, priority and
transparency, the character ROM window, the RAM file, a typed line in
BASIC 5Z001 and Flappy across two Quick Disks.
`[mz]` includes monitor replay, Quick Disk writes and state restore,
GDG operations and cassette recording. See the [work log](sharp-progress.md).

MAME marks both machines as incomplete. The GDG scroll window, exact
palette intensities, read combinations and video bus waits
need further hardware checks. Scanline rendering does not reproduce
mid-line changes: on the MZ-1500 only palette and priority writes could
show one, as video RAM writes wait for blanking. The Willy loader was seen waiting at F37A. The
local 5Z001 image was changed for the Unicard's own Quick Disk ports
(74–77), so BASIC reaches Ready but reports `QD:Unformat error` when it
looks for a program to start. The MZ-700J's monitor has the MZ-1500's
NTSC clock constant, yet that model still uses the PAL raster. The optional floppy controllers described above
remain limited to the older machines.

## References and licences

* Sharp, [*MZ-1500 Owner's Manual*](https://www.8bity.cz/files/Sharp/Sharp_MZ-1500_Owners-Manual_GS_OCR.pdf) (Japanese):
  timing (pp.61, 66), the PIO and its timer pins (p.67), the video priority, PCG windows, the RAM file and the sound
  outputs (p.79).

* Sharp MZ-700 Service Manual, pp.5–7, 11–14 and 31. MZ-700 Owner's Manual, pp.117–118.
  MZ-80K Service Manual, pp.6–8. The manuals and local ROMs are reference material.
* Intel 8253 programmable interval timer mode diagrams. The [timer](../src/devices/io/i8253/README.md)
  is a Vitrine implementation.
* Bernd Krueger-Knauber's documented MZ-1E05 disassembly (`mz-1e05.asm`, Ideal Line) and the
  MZ-1E05 and MZ-80FD ROMs (local). The MZ-1E05's MB8876 ports and the MZ-80FD's F8–FB protocol are
  modelled from these.
* michalhucik's mzdisk (GPL-3.0): FSMZ, MZ CP/M and MRS layouts, DPB presets and directory rules,
  ported in behaviour to `devices/storage/floppy/analysis/disk_info.cpp`. See
  [third-party notices](../THIRD-PARTY-NOTICES.md).
* The shared WD1772 controller (`devices/storage/floppy/controllers/wd1772/`), FluxDisk and
  Extended DSK handling.
* MAME Sharp drivers `mz700.cpp` and `mz700_m.cpp` (GPL-2.0-or-later), `mz80.cpp`, `mz80_m.cpp`,
  `mz80_v.cpp` and cassette format `mz_cas.cpp` (BSD-3-Clause). See
  [third-party notices](../THIRD-PARTY-NOTICES.md).

## Checks and limits

The Windows debug build passed 17 cases tagged `[mz]` (120 assertions), including 8 `[mzdisk]`
cases (63 assertions): FSMZ/CP/M/MRS catalogues, the MZ-1E05 ROM booting the real MZ-800 BASIC
disk to `IPL IS LOADING MZ.2Z046`, a synthetic FSMZ disk booted through the ROM whose payload
writes a directory sector, formats a track with Write Track and adds `NEWFILE`, write-back through
`MediaBay::written`, savestate restore of the disk writes, reset, and deterministic replay with
the interface fitted; MZ-80FD boots a synthetic raw FM disk to its payload. `[floppy]` passed 116
cases (1,618,659 assertions), including the new WD1791/READY and inverted-bus WD1772 tests. CLI
`disk-info` listed the FSMZ catalogue (5 files, 170K free) and the MZ CP/M SD/HD catalogues
(MZ-800 CP/M 4.1 and Martin 1.44M). A CLI PNG dump of the MZ-700 with the MZ-1E05 and the
MZ-800 BASIC disk showed the monitor's `*F` prompt and `IPL IS LOADING MZ.2Z046` in white on the
blue screen inside the black border. Local cases skip without their dumps.

* The supplied MAME MZ-700 driver maps four direction bits on E008. Both sets of player controls
  currently feed those bits. Fire controls use spare row 9 contacts as an approximation. Independent
  MZ-1X03 signalling and trigger wiring remain unverified.
* Both colour ROM sets currently use the PAL raster. The active line is fetched as a unit. The WAIT
  window approximates BLNK with the active picture. The A's origin follows the monitor work area.
* The local Games directory contained 84 MZF files. Header sizes matched all 84. Only the two games
  above were run. Sampled cassette playback and recording still need hardware capture comparisons.
* **MZ-1E05:** the ROM is a bootstrap only (there is no format or DOS code in the 4K); the MZ-800
  Disk BASIC 2Z046 loads and jumps to 0000 but uses MZ-800-only ports (D3, FD, FE and memory
  mapping) and halts under the MZ-700's hardware. No MZ-700 disk software or FSMZ image survives
  locally. Tests therefore use an FSMZ disk generated in code; the boot payload exercises the
  ROM, Read Sector, Write Sector and Write Track (format) through the CPU and controller.
  CP/M 4.1 and Martin 1.44M list; the Lemmings sample's directory is unreadable (empty catalogue).
  The MB8876's exact READY/drive-select timing beyond the ROM's poll is inferred from the
  disassembly.
* **MZ-80FD:** no real image or DOS exists locally; the ports F8–FB protocol is inferred from the
  1K ROM and only the boot read command (&70) is modelled. Write, format and the MZ-80FI/O card's
  drive-select details beyond the ROM's accesses are open. The boot ROM's 1K file is mapped at
  F000–F3FF; the upper half of the file (the ROM map's second 512 bytes) is not executed by the
  boot path.
* **MZ-1E14 Quick Disk** remains unbuilt for the MZ-700.

## Decisions

* **MZ-1E05 on the shared WD1772.** The controller is the shared `Wd1772` with two additions:
  `set_inverted_bus` (complement every register transfer, as the MZ-1E05's MB8876 bus is wired)
  and `set_1791` (1791/MB8876 IBM sector lengths, 1770 step rates, external motor, READY in status
  bit 7). The FDC is clocked in slices of 64 CPU cycles and flushed before every register access,
  so the ROM's status/DRQ polling sees byte timing while idle spin-up and rotation stay cheap.
* **Side mapping.** The MZ-1E05's head latch bit 0 and the sample DSK images establish that
  interface head 0 is the flux side the DSK stores as side 1 (sector H = 0), and head 1 is side 0.
  This makes the FSMZ block-16 directory at logical track 1 (head 1, flux side 0) readable and
  round-trips through Extended DSK without changing sector IDs.
* **Boot without a local DOS.** Since no MZ-700 disk software survives and the MZ-800 Disk BASIC
  cannot run on MZ-700 hardware, the core's disk tests boot generated FSMZ disks through the
  real MZ-1E05 ROM. The write tests use payloads loaded by that ROM: one writes a new directory
  sector, another formats a complete 16 × 256-byte track with Write Track. This satisfies the
  read, write and catalogue checks without inventing a DOS.
* **Catalogue location.** FSMZ/MZ CP/M/MRS catalogues are implemented in the shared
  `analysis/disk_info.cpp` (as the +3DOS, TR-DOS, Acorn and MDOS readers are), so `vitrine-cli
  disk-info`, the disk panel and core `DiskInfo` all agree; the readers never mutate the disk.
* **MZ-80FD model.** With no images to check against, the ROM's port usage is modelled as an
  abstract sector-stream controller: F8 drive select on read, F9 track/side and status, FA command
  and result, FB data; raw `.dsk` images are 35 × 2 tracks of 16 × 128-byte FM sectors. Write and
  format commands are left open rather than guessed.

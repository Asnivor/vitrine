<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Didaktik 80

Didaktik Skalica's Didaktik 40 and 80 (1991) were disk interfaces for the Spectrum and its
Czechoslovak clones (the Didaktik Gama, M and Kompakt): a WD2797, two drives (5.25" 40-track on the D40,
3.5" 80-track on the D80), a 14K ROM with MDOS, 2K RAM, an 8255 for a joystick and a printer, and
a snapshot button. Built 2026-11-02. Its later board, with MDOS 2 and a WD37C65B in the 2797's place,
was added on 2026-11-03 (see [MDOS 2's board](#mdos-2s-board)).

## Using it

- **Setting:** the sync setting "Disk interface", choice "Didaktik 80 (MDOS)", or "Didaktik 80 (MDOS 2)"
  for the later board. It fits the 48K, 128 and +2, like the +D.
- **Firmware:** `zx.d80`, either of TOSEC's MDOS 1 dumps:
  - MDOS v1.0 (1992), 14K, the preferred one;
  - MDOS v1.0 (1991), 16K: the ROM's 14K with its 2K of RAM dumped after it. The core uses the first
    14K.
  - TOSEC's "MDOS v2.0 (1993)" is not one: it is MDOS 2, for the later board. That is `zx.d80mdos2`,
    TOSEC's 16K dump (82670fda…, the ROM with its RAM after it) or MAME's `mdos20.bin` (e8d33550…).
- **Booting:** MDOS starts at reset, then hands over to BASIC. `RUN` with no program loads the
  disk's program (Ultrasoft's disks say "Zadaj RUN!").
- **Disks:** the "Disk (D1)" and "Disk (D2)" slots take D80 and D40 images.
  - A D40/D80 holds 512-byte sectors numbered from 1, cylinder by cylinder with the sides together.
  - The boot sector gives the geometry, as Fuse's `disk.c` reads it: &B1 bit 4 is two sides, &B2
    the cylinders and &B3 the sectors a track. An 80-track two-sided D80 (819,200 bytes) is laid out
    as an MGT image.
  - The code is `devices/storage/floppy/formats` (`is_d80_image`, `flux_from_d80`,
    `d80_from_flux`).
  - The flux and sector formats every drive takes (DSK, HFE, SCP, IPF, UDI, FDI) work too.
- **Catalogue:** `vitrine-cli disk-info` and the disk panel read MDOS's directory
  (`devices/storage/floppy/analysis/disk_info.cpp`, `read_mdos`). It is the disk's logical sectors
  6-13: 128 entries of 32 bytes, each a Spectrum tape header (type letter P, B, N or C, or S for a
  snapshot; name; length; two parameters) and the file's first logical sector. A zero-length entry is a label, like
  Ultrasoft's "Zadaj RUN!".
- **Write-back:** a written disk goes back as a D80, or a D40 for a `.d40` file.

## The hardware, as built

It's a fourth kind of `MgtInterface` (`src/cores/zxspectrum/hardware/mgt_interfaces.*`), sharing the
+D's drives, slots and disk panel. Fuse's `peripherals/disk/didaktik.c` was read for the wiring; the
code is Vitrine's own.

- **Paging:**
  - An opcode fetch from &0000 or &0008 pages it in before the fetch reads, so the reset's first
    fetch runs MDOS.
  - A fetch from &1700 pages it out, also before the fetch reads.
- **Memory while paged in:** &0000-&37FF is the 14K ROM, &3800-&3FFF the 2K RAM.
- **Ports** (they answer whether paged in or not):

  | Port | What |
  |---|---|
  | &81, &83, &85, &87 | The WD2797's status/command, track, sector and data registers |
  | &89 (A1, A2 not decoded) | The latch (write) |

- **The latch:**
  - b0 selects drive 1 and b1 drive 2;
  - b2 and b3 run their motors;
  - b6 lets the 2797's DRQ through to the Z80's NMI, b7 its INTRQ.
- **The NMI:** checked after each instruction, as the Opus's is. The ROM moves each byte in its NMI
  handler.
- **The WD2797:** the WD1772 model's 2797 mode (`set_2797`), at 1 MHz.
  - Steps at 6, 12, 20 or 30 ms; e waits 30 ms.
  - It has no motor line, and its READY is tied high, as in Fuse.
  - h loads the head (Type I's status bit 5).
  - It picks the side from a Type II or III command's U bit (its SSO output). The
    side in an ID is not compared: MDOS's FORMAT writes 2 there on the second side, the value of the U bit, and
    then reads those sectors.
  - Type II's L bit chooses the sector length codes: 0 gives 256, 512, 1024, 128; 1 the IBM order.
- **The snapshot button** (the "Snapshot Button" control, under "Disk Interface"): it holds the NMI.
  - With MDOS paged out, the Spectrum ROM's NMI fetch at &0066 then reads `RST 0`, as Fuse does it.
  - The jump to &0000 pages MDOS in. MDOS's entry there is a trap: it looks up the address on the
    stack (&0067) in its table at &019A, whose entry is the snapshot handler at &02E7.
  - That handler saves the registers and the 48K (from &3F80, &C080 bytes) to drive 1 as
    `SNAPSHOT00`, type S (the number counts up), then returns to the program. There is no menu.
  - On a full disk it gives up without a word. Ultrasoft's disks are mastered full: their FATs
    mark every cluster past the files used.
  - MDOS's own &0066 is `JP (IX)`, its disk byte mover, so the button does nothing special while
    MDOS is working.
- **Not modelled:** the 8255 (its joystick and printer ports). Reads there float to &FF, as in
  Fuse.
  - Its joystick port is port A at &1F, laid out as the Kempston's, so a game reads it the same
    way. For a joystick, use the core's Kempston setting.

## MDOS 2's board

The Didaktik 80 with MDOS 2 (1993) is a later board, which Fuse doesn't model. MAME's
`bus/spectrum/d40.cpp` (BSD-3-Clause, MetalliC) was read for its wiring; the code is Vitrine's own.
- **The same:** the paging (fetches from &0000 and &0008 page in, from &1700 out), the 14K ROM and 2K
  RAM, and the snapshot button.
- **The controller:** a WD37C65B, a uPD765 with a PC-style digital output register (DOR), modelled
  by the +3's and CPC's `Upd765`. MDOS 2 polls it; there's no NMI from it.

  | Port | What |
  |---|---|
  | &81, &83 (A1 not decoded) | The 765's main status register |
  | &85, &87 | Its data register (written; reads give the result and data bytes) |
  | &89-&8F (A1, A2 not decoded) | The DOR: b2 low holds the controller in reset, b4 and b5 run the motors |

  The drive is the one each command names. The DOR reads back as written.
- **READY isn't connected** (MAME's `set_ready_line_connected(false)`): the 765 sees every drive
  ready. This matters at boot. MDOS 2 finds out what each drive is by recalibrating it and seeking
  to 46, 7 and 6 with no disk in, and if the drives answer Not Ready it later stops with
  "Bad device type". `Upd765::ready_tied` models it: seeks and Sense Drive Status see the drive
  ready with or without a disk or its motor, and no ready change interrupts. A read or write with
  no disk turning still ends in Not Ready (a real one would wait for index pulses that never come).
- **The snapshot button:** a fetch from &0066 pages MDOS 2 in, since it has its own NMI handler
  there (no `RST 0`). The NMI is the button's alone, and only while MDOS 2 is paged out. This
  follows MAME and hasn't been tried against a disk.

## Tests

- **Didaktik 80** (`src/cores/zxspectrum/tests/mgt_interface_tests.cpp`, local): on a 48K, MDOS boots
  to BASIC, and `RUN` loads TOSEC's D80 of Ultrasoft's Jet-Story to the game's menu. MDOS takes
  about 160 frames to hand over to BASIC, and the game some 1100 to load and unpack.
- **Didaktik 80 with MDOS 2** (local): MDOS 2 boots to BASIC in about 90 frames, and `RUN` loads the
  same Jet-Story to its menu. A state saved at half way and reloaded runs the same.
- **`Upd765::ready_tied`** (`src/devices/storage/floppy/tests/upd765_fdc_tests.cpp`): an empty drive
  with its motor off seeks to 46 and back, reports ready and track 0, and a Read ID reports Not Ready.
- **D80 images:** TOSEC's Tetris 2 is read and written back byte for byte, and its MDOS catalogue
  read.
- **The snapshot button:** on Tetris 2 with its FAT's spare clusters freed, MDOS saves
  `SNAPSHOT00` (type S) and BASIC carries on. The disk panel's catalogue is re-read after the
  machine writes (`FluxDisk::changes`).

The ROMs and disks are local, in `tests/data/local/firmware/zxspectrum` and
`tests/data/local/zx/d80`.

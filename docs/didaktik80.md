<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Didaktik 80

Didaktik Skalica's Didaktik 40 and 80 (1991) were disk interfaces for the Spectrum and its
Czechoslovak clones (the Didaktik Gama and M): a WD2797, two drives (5.25" 40-track on the D40,
3.5" 80-track on the D80), a 14K ROM with MDOS, 2K RAM, an 8255 for a joystick and a printer, and
a snapshot button. Built 2026-11-02.

## Using it

- **Setting:** the sync setting "Disk interface", choice "Didaktik 80 (MDOS)". It fits the 48K, 128
  and +2, like the +D.
- **Firmware:** `zx.d80`, either of TOSEC's MDOS 1 dumps:
  - MDOS v1.0 (1992), 14K, the preferred one;
  - MDOS v1.0 (1991), 16K: the ROM's 14K with its 2K of RAM dumped after it. The core uses the first
    14K.
  - TOSEC's "MDOS v2.0 (1993)" is not taken. It is MDOS 2, written for a later board with an
    8272-style controller (it polls a main status register at &83, moves data at &87 and writes a
    latch at &8F), which Fuse doesn't model either. Booted on this WD2797 wiring it waits on the
    wrong status bits and runs away.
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
  - It picks the side from a Type II or III command's U bit (its SSO output), and a Type II compares
    the ID's side with it.
  - Type II's L bit chooses the sector length codes: 0 gives 256, 512, 1024, 128; 1 the IBM order.
- **Not modelled:**
  - the 8255 (its joystick and printer ports): reads there float to &FF, as in Fuse;
  - the snapshot button.

## Tests

- **Didaktik 80** (`src/cores/zxspectrum/tests/mgt_interface_tests.cpp`, local): on a 48K, MDOS boots
  to BASIC, and `RUN` loads TOSEC's D80 of Ultrasoft's Jet-Story to the game's menu. MDOS takes
  about 160 frames to hand over to BASIC, and the game some 1100 to load and unpack.
- **D80 images:** TOSEC's Tetris 2 is read and written back byte for byte.

The ROMs and disks are local, in `tests/data/local/firmware/zxspectrum` and
`tests/data/local/zx/d80`.

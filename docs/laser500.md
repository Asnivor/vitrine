<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# VTech Laser 350, 500 and 700

Core id `laser500`: VTech's second family of home computers, from about 1985, sold mostly in Italy and France. They have
nothing in common with the Laser 200 and 310 (the core `vtech`) but the maker, the tape's bits and the joysticks.

## 1. Status

Written 2026-12-23. The hardware was first tried in a prototype with the machines' own ROM; the tests of the core are in
`src/cores/laser500/tests/`.

- **Models:** `laser-350` (16K, a small keyboard), `laser-500` (64K), `laser-700` (128K, the disk interface built in).
- **Media:** cassettes as `.wav`, `.csw`, `.cas` and `.bin` (a program from memory); two disk drives with `.nic` images;
  saving to both.
- **Controls:** every key, the RESET key too, two joysticks with two buttons. A parallel printer. English, French and
  German keys.

Open: cartridges and the serial interface (no software for either was found); memory expansions of the 350 and 500; the
350's keyboard has no photograph to check it against.

## 2. Loading

| File | What to do |
|---|---|
| A tape (`.wav`, `.csw`, `.cas`) | `CLOAD`, Return, Play; then `RUN`. `CRUN` does both. The ROM prints the name while the tape turns and may pick it up again in the middle of a bit: LOADING ERROR, then, so try again (H-Tron's recording fails more often than not; its `.bin` always loads) |
| A program from memory (`.bin`), in the tape slot | the same. Some are packed and unpack themselves on the first `RUN`; a second `RUN` starts them |
| A disk (`.nic`) | put it in and switch the machine on (Power); it starts by itself |

**Disks go in before the power.** The ROM looks for the disk interface once, when the machine is switched on, and if it is
there it waits for a disk for ever, as the real one does. So the core connects the drives only if a disk is in by then
(the setting "Disk drives" can say otherwise). A disk put in later needs Power, not Reset, which keeps the program.

The 350 hasn't the memory for VT-DOS and says so.

## 3. The hardware

- **CPU:** Z80A at 3.694682 MHz (14.77873 / 4). Every access to memory or a port takes one T-state more. This was measured
  on a real machine (MAME's reports 07094 and 07141), and the tapes' speed fits it.
- **Memory:** four windows of 16K; ports &40 to &43 say which bank is in each. 0 and 1 are the ROM, 2 the machine's
  registers (in its last 6K), 3 the 350's RAM, 4 to 7 the 500's, 8 to 11 the rest of the 700's, 12 to 15 a cartridge.
- **Keyboard:** read in bank 2: A0 to A7 low choose the first eight lines, A10 low one of four more by A8 and A9. The two
  groups are read together; CP/M counts on it. Two contacts of line 5 say which country's keys these are. Bit 7 is the
  tape, upside down.
- **Written to bank 2:** bit 0 the speaker, bit 2 the tape, bit 3 text or graphics.
- **Picture:** 640 x 192 dots of 14.78 MHz in a border, from the last RAM bank (the 350's only one). Port &44: bits 0 to 2
  the kind, bits 4 to 7 the border; port &45 the two colours of the kinds that have no more. The lowest bit is the left dot.

  | Kind | Text | Graphics |
  |---|---|---|
  | 0 | 40 columns, two colours a character | 640 x 192, two colours |
  | 1 | 80 columns, two colours | 640 x 192, two colours |
  | 2 | | 320 x 192, two colours for each eight dots |
  | 3 | | 160 x 192, sixteen colours |
  | 4, 5 | | 160 x 96, sixteen colours |
  | 6 | | 320 x 192, two colours |
  | 7 | | 160 x 192, two colours for each eight dots |

- **Interrupt:** one a frame, when the picture is drawn. The frame here is 312 lines of 236 T-states (50.18 Hz); its
  length and the pulse's haven't been measured. The picture is drawn a line at a time.
- **Printer:** data to port &0E, any write to &0D is the strobe, bit 0 of port 0 reads busy.
- **Joysticks:** VTech's unit at ports &20 to &2F, an address line for each of its four buffers. `JOY(0)` is the first
  one's direction, `JOY(1)` and `JOY(2)` its buttons, 3 to 5 the second's.

### The disk interface

Ports &10 to &13, a shift register and nothing more: the ROM and the DOS turn the motor's phases and do all the coding, as
on an Apple II.

| Port | Bits |
|---|---|
| &10 | 0 to 3 the motor's phases, 4 the drive on, 5 the second drive, 6 reading (0: writing), 7 the second side |
| &11 | &FF: the bytes written get two more cells, which makes a gap a reader can find a byte's start in |
| &12 | 7 a byte is ready (or wanted), 0 write protected |
| &13 | the byte |

The owners' document gives port &11 as a choice of 8 or 16 bits by bit 0, which can't be: VT-DOS writes &FF and &D5 there
and both have it set. Two more cells after &FF is what makes both the ROM's reading and the DOS's `INIT` work. Writing
starts in that state, as the DOS saves a sector without asking for it.

A drive without a disk reads noise. The image's format is described in
`src/devices/storage/floppy/formats/laser_nic/README.md`, the tape's in
`src/devices/storage/tape/formats/laser500_tape/README.md`.

## 4. Compatibility

In the prototype, with the right picture: Amsterd, Astronave Farmer, Boxing, City Invasion, Cross Bomber, Cross Chase,
Cross Shoot, Dogbuster, Haunted House, H-Tron, Magazzino, Mariel, Mastermind, Matchbox, Mine Killers, Moon Lander,
Say-Mon and VTech's examples.

Disks: CP/M 2.2 (fifteen images, to its prompt, `DIR` and `STAT`), a Chinese CP/M, VT-DOS 1.0 and 1.1 (`DIR`, `SAVE`,
`LOAD`, `INIT`), Logo 2.1, CCDOS. Two of the archive's disks hold only data, and one copy of VT-DOS 1.1 (`vt-dos-11.nic`)
is a bad dump.

## 5. Sources

MAME's `src/mame/vtech/vtech2*.cpp` (GPL-2.0-or-later, Juergen Buchmueller); the owners' documents on the ports, memory
and disk interface; the machine's ROM, VT-DOS and CP/M; a photograph of a Laser 700 for the keyboard.

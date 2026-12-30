# Sage II

**Status (2026-12-26): works.** The ROM tests the machine and starts CP/M-68K 1.1 and the p-System (IV.13 and Stride's
IV.21) from their disks, to their prompts; programs run, the filer lists the disk, and a file renamed under CP/M-68K is
written back to the disk's image. The ROM's debugger answers. Runs at about 9 times real time. Our own test ROM
passes with its digests pinned. No card: no free photograph of a Sage II was found.

## The machine

Sage Computer Technology (Reno, Nevada), 1982: a 68000 at 8 MHz with 128K to 512K of RAM and two 5.25-inch drives of
640K in a low box. It has no picture or keyboard of its own; a terminal at 19200 baud is its console. It was sold with
the UCSD p-System, and CP/M-68K was offered too. One model, `sage2`. The Sage IV (a hard disk, a second board with four
more serial ports, up to 1M) is not here: MAME has no working driver for its hard disk controller and we have no ROM.

## The hardware as emulated

| Address | What |
|---|---|
| `000000` | RAM. After a reset the ROM is here, until the first read of the ROM at its own address |
| `FE0000` | the ROM, 8K, twice |
| `FFC001` | 8253 (U75): counter 0 divides 64 kHz for U74; counters 1 and 2 divide 615.4 kHz for the two serial chips |
| `FFC021` | 8255: switches J7 (A) and J6 (B); the drives' lines (C) |
| `FFC031` | 8251, the second serial port: nothing is on its line |
| `FFC041` | 8259 |
| `FFC051` | uPD765 |
| `FFC061` | 8255: the printer's data (A), the printer's and the disk's status (B), control lines (C) |
| `FFC071` | 8251, the terminal |
| `FFC081` | 8253 (U74): counter 0 to the 8259's input 6; counter 1 divides 64 kHz for counter 2, to input 0 |

Each device is on the low byte of its words. The 68000's interrupts are level 1 from the 8259 (which gets no
acknowledge: the program asks it by its poll command), level 5 for a character from the terminal, and level 6 for the
disk controller when the 8255's FDIE line lets it through. The controller's own drive select lines go nowhere: the 8255
selects the drive, turns the motors and gives the controller's READY input, its terminal count and its reset.

Time is the 68000's clock. The timers, the serial lines and the 8259's inputs are brought up to it 64,000 times a
second; the disk controller with every bus cycle while it has a command.

Decisions and assumptions:

- **Nothing answers with a bus error.** An address without memory or a device reads as FF, as in MAME's driver. The ROM
  sizes the memory by writing and reading back (at `01A2`), with a bus error only as its second way out.
- **The terminal** is our ASCII terminal as a TeleVideo (the choice of its codes is a setting). It always sends 8 bits
  without parity, so switch 4 of J7 (parity) is off.
- **J7** is 19200 baud, no parity, 96 tracks an inch, no service mode; the setting "Starts from" is its switches 5 and 6.
  **J6** is 7, the IEEE-488 address as MAME has it.
- The IEEE-488 controller (TMS9914) and the modem's lines are not there. The second serial port takes what is sent to
  it and nothing comes back.
- The printer on the second 8255 takes each byte at its strobe and acknowledges it as the strobe ends.
- `SI+` of the second 8255 is taken to be low while the port is still an input after a reset.
- **The disk controller's READY changes share one interrupt** (`ready_changes_share_irq`). Let go with READY up it finds
  four units changed; the ROM (`17C4`) and the p-System's BIOS (`7E442`) take one Sense Interrupt Status and then wait for
  the interrupt of their RECALIBRATE, which must not be one of the other three.
- **TxRDY falls for a moment at each character written**, also when the 8251 can send it at once: the systems send each
  character from the 8259's interrupt for the one before (the p-System's BIOS at `7D454`), and the 8259 wants an edge.
- With no disk in the drive the ROM says "Drive Error" and its debugger asks for a command (`DM from to` shows memory,
  `DR` the registers).

## References

- MAME `src/mame/sage/sage2.cpp` (BSD-3-Clause, Curt Coder): the memory map, the ports' bits, the interrupts' wiring.
  `licenses/MAME-sage2-BSD-3-Clause.txt`.
- The machine's own ROM, read as a program to see what it asks of the hardware.

## Firmware

| Id | File | SHA-1 |
|---|---|---|
| `sage2.u17` | `sage2.u17`, 4096 bytes, the even bytes | `041cd9d4617473d089f31f18cbb375046c3b61bb` |
| `sage2.u18` | `sage2.u18`, 4096 bytes, the odd bytes | `99436a6d166aa5280c3b2d28355c4d20528fe48c` |

Both from MAME's `sage2` set; local only. The ROM calls itself "SAGE II Startup Test [1.2]".

## Controls and settings

The terminal's keyboard (`cores/shared/terminal_keyboard.h`), with Reset and Power.

- Sync settings: `model`; `ram` (128, 256 or 512K); `boot` (the left drive's disk, or the ROM's debugger); `terminal`
  (TeleVideo, ADM-3A or VT52 codes).
- Settings: `phosphor`, `bell_volume`.

## Media

Two slots, `disk1` (the left drive, which the machine starts from) and `disk2`: 80 tracks, two sides, eight sectors of
512 bytes (640K), as `.imd`, `.td0`, `.dsk` or plain sectors (`.img`). A disk that was written is kept as `.img`.

A system disk in the left drive starts by itself. Nothing is typed to load.

## Tests

`src/cores/sage2/tests/sage2_tests.cpp` (`[sage2]`, local firmware and disks), five cases: the ROM's banner, memory
count and "Drive Error 0A" without a disk; 128K and the debugger's `DM`; CP/M-68K with `DIR`, `REN` and the written
image; the p-System's welcome, filer and directory; a replay from a state while the disk is read. All pass (second
build, 2026-12-26). `vitrine-cli verify-determinism --core sage2` passes.

Our own test ROM, `tests/roms/sage2/` (three cases: 512K with four keys, 128K on an ADM-3A, 256K on a VT52 set for
the debugger): memory, switches, both timers through the 8259, the 8255's and the 8251's interrupts, the printer's
acknowledge, the disk controller's answers, the bell and the keys.

Looked at: the test ROM's pictures, and CP/M-68K's directory on the screen (`run --dump`).

## What the systems show

The disks as they come are set for no particular terminal: the p-System IV.13's `SYSTEM.MISCINFO` has no cursor codes,
so its prompt lines follow one another down the screen instead of staying on the top line, and it clears the screen
with a form feed. That is the disk's setting (its SETUP program changes it), and it looks the same with each of our
three terminal types; TeleVideo stays the default.

## Open items

In the issue tracker, under [`core: sage2`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+sage2%22).

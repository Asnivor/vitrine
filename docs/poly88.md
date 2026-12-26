<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Poly-88 (`poly88`)

**Status:** the monitor with its front panel, Tiny BASIC from the ROM sockets, tapes in both of the machine's modes,
PolyMorphic's BASIC from its tape and BASIC programs from theirs. Not there: saving to tape, the Poly-8813's disks, the
single-step circuit, a printer.

PolyMorphic Systems' computer of 1976: an 8080A at 1.8432 MHz in a small orange S-100 box, sold round the company's
Video Terminal Interface board, which gives the picture and takes the keyboard.

## The machine

| Address | |
|---|---|
| 0000-03FF | the monitor (version 4.0) |
| 0400-0BFF | two more ROM sockets: Tiny BASIC |
| 0C00-0FFF | the board's 512 bytes of RAM, twice |
| 2000 upwards | RAM cards of 16K (`ram`: one to three) |
| F800-FBFF | the video board's memory: 16 lines of 64 |

| Port | |
|---|---|
| 00, 01 (and 02, 03) | the cassette interface's 8251 |
| 04-07 | written: the baud rate; bit 5 takes the board's ROM and RAM out of the memory |
| 08-0B | written: the interrupt is put out |
| F8, F9 | the keyboard's code, and bit 0 low while one waits |

A byte of the screen with bit 7 set is a letter of the MCM6571 (7 by 9 dots in a cell of 10 by 15; the letters with
tails are drawn three lines lower). Without it, its low six bits are six blocks, two across and three down, dark where
the bit is set: 128 by 48 blocks over the whole screen.

The interrupts are restarts, the lowest first: RST 4 the 8251, RST 5 the keyboard, RST 6 the mains' 60 Hz. The keyboard
is a plain ASCII one (`AsciiKeyboard`); its capitals lock is down, as the monitor and the BASICs want capitals.

**The cassette.** A tape is a `.cas` file: the characters as the 8251 would have had them from the interface, sync
bytes and all, which is how the tapes at deramp.com are kept. It turns while the 8251's receiver is on and gives one
character in each character's time: eleven bits at 300 baud in "byte" mode, eight at 2400 in "Polyphase". The same file
loads in either mode, since the two differ in how the bits are recorded and not in what they say. If the program hasn't
taken a character when the next is due, the tape waits (a real one would have lost it). The 8251 is modelled as far as
the tape needs: its mode and sync characters, hunting, the receiver, and the send buffer's "ready" bit, which
PolyMorphic's BASIC keeps busy so as to get no interrupts for sending. What is sent goes nowhere.

## Using it

- At switch-on the monitor shows a cursor and waits. **Ctrl-Z** is the front panel: the registers and the memory at the
  program counter; `L` and an address shows memory there, `I` enters bytes, `S` and a register's letter sets it, `G`
  goes on, `X` runs one instruction.
- **Ctrl-C** starts Tiny BASIC (its ROMs put themselves in the keyboard's way at a reset).
- **P** or **B**, a tape's name and Return loads it in Polyphase or byte mode and runs it; with no name the monitor only
  lists the records that pass. Starting a tape from the shelf types `P` and the name in the tape's first record.
- PolyMorphic's BASIC (`BASIC.CAS`) loads its programs with `LOAD name` (in byte mode: a few minutes), `RUN` runs them.

## Firmware

`poly88.monitor` (1K), `poly88.rom2` and `poly88.rom3` (Tiny BASIC, optional), and `poly88.characters`, the MCM6571,
which is the same ROM as the Aamber Pegasus's.

## Tests

- `src/cores/poly88/tests/poly88_tests.cpp` (local ROMs and deramp's tapes): the front panel, Tiny BASIC, a tape listed
  by the monitor, BASIC loaded from its tape by the shelf's script.
- `tests/roms/poly88/`: our own monitor and characters; it reports the RAM cards, the board's RAM, the 8251's status
  and the mains' interrupt, shows the block patterns and echoes keys.

## Sources

MAME's `poly88.cpp`, `poly88_m.cpp` and `polyvti.cpp` (BSD-3-Clause) for the map, the ports and the picture; the
monitor's own code for what it expects of the tape; [deramp.com](https://deramp.com/downloads/polymorphic/) for the
tapes.

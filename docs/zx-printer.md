<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The ZX Printer

Sinclair's ZX Printer (1981) printed 32 columns on 4-inch aluminium-coated paper. Two styli on a belt crossed the
paper, and a spark through whichever was on it burnt away the coating, leaving a dark dot. The 48K ROM drives it for
`LPRINT`, `LLIST` and `COPY` (a copy of the screen's top 22 lines). The 128's ROM does the same in 48K BASIC; its own
BASIC sends LPRINT to the RS232 port.

Built 2026-11-03 (`src/devices/printer/zx_printer/`), ported from Fuse's `printer.c` (GPL-2.0-or-later;
Fuse's is after Ian Collier's xz80; see THIRD-PARTY-NOTICES).

## Using it

- **Setting:** the sync setting "ZX Printer" (off by default). It fits the 16K, 48K, 128 and +2. It is not fitted to
  the +2A and +3, whose expansion port changed.
- **Not with the +D, DISCiPLE or Didaktik 80:** the printer answers every port with A2 low, as their disk controllers'
  ports are. Choosing both stops the machine starting, with a message saying why. (Fuse turns the printer off with the
  +D.) The Opus Discovery, with no ports, is fine.
- **What it prints** is kept as a picture, the dots black on white, one pixel each, 256 across:
  - the GUI writes `userdata/printer/zxspectrum-<date>-<time>.png` as printing starts, rewrites it every 5 seconds
    of play, and saves it as the session ends;
  - `vitrine-cli run --printer FILE` writes the picture to FILE with `.png` for its extension as the run ends.
    FILE itself is only made if another printer prints too (the Interface 1's RS232 printer).
  - the GUI and command-line runner also write a `.txt` file beside the picture, with the lines of text in it (the Spectrum);
    a character without an exact normal or inverse 8x8 match is a space.
- No firmware: the ROM drives it.

## The hardware, as built (Fuse's model)

- **Port:** any port with A2 low (the ROM uses &FB). The printer only listens to writes, so they reach everything
  else too. A read is ANDed with whatever else answers. During RZX playback, the recording's value is used.
- **Written:** bit 2 high stops the motor; low runs it, slowly if bit 1 is high. Bit 7 powers the stylus.
- **Read:** stopped, &3E: bit 6 low says a printer is there (the ROM's COPY returns at once if it is high). Running:
  - bit 0, the encoder, is high once the stylus has passed the dot last written to, so the ROM waits for it before
    writing each dot;
  - bit 7 is high as a stylus reaches the paper (dot times -10 to -1) and while the stylus is on.
- **Timing:** a line is 384 dot times, stylus to stylus. Dot time 0 is the paper's left edge, 64 dot times after the
  line starts, and the paper takes 256. A dot time is 220 T-states running fast and 440 slowly (the ROM slows it for
  the last two lines, so the paper stops cleanly). A change of speed mid-line is taken as the next line starts.
- **The paper's run out** at any one write is limited to Fuse's 400 frames, so a motor left running doesn't feed out
  metres of blank paper.
- **The state** keeps the motor, the stylus and the line so far. What has been printed is output, like the sound, and
  is not part of the state.

### Beyond Fuse: a line's last dot

Fuse takes each dot's colour from the stylus as the dot ends. After a line's last dot, the ROM's COPY and LPRINT
set the next line's speed with an OUT about 160 T-states later, turning the stylus off before dot 255 ends. So
Fuse's model loses the right-hand column of dots, though the stylus was on for most of that dot time.

Here a dot is burnt if the stylus was on for at least 120 T-states of it (`ZxPrinter::kBurnCycles`), even if it went
off before the dot ended. The ROM's lag into the dot after an ordinary one stays below that. Its poll of the encoder,
slowed by contended I/O, is under 100 T-states, so dots don't smear into their neighbours.

## Tests (`src/cores/zxspectrum/tests/zx_printer_tests.cpp`, tag `[zxprinter]`)

- The port: stopped, starting, the stylus reaching the paper, the encoder, and a line of 8 dots.
- **COPY prints the screen:** a pattern poked into the screen's top 176 rows, then `COPY` typed on a 48K. It prints
  exactly 176 rows, each dot for dot as the screen has it, the last column included.
- **Text:** 8x8 cells made from a test font decode as text, including inverse cells and unmatched cells as spaces.
- Not fitted (no printer service), and not on the +2A.
- Not with the +D (local: the +D's ROM): the message names the ZX Printer.
- Determinism with the printer fitted.

## Open items

In the issue tracker, under [`core: zxspectrum`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+zxspectrum%22).

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Videx Videoterm

An 80-column text display (1980) on a card for slot 3 of the Apple II and II+, whose own screen has 40 columns of capitals.
CP/M, Pascal and many word processors look for it. In BASIC, `PR#3` starts it.

## How it works

- **Ports**, $C0B0 to $C0BF: a 6845 CRTC, its register number at even addresses and the register at odd ones. Address bits 2
  and 3 of any access choose which 512 bytes of the card's 2K of text are in the window.
- **Memory.** $C300 to $C3FF is the last quarter of the 1K program. An access there also puts the card at $C800, until one
  to $CFFF: the program at $C800 to $CBFF, the window at $CC00 to $CDFF.
- **Picture.** 80 columns by 24 rows of characters 9 dots wide, of 9 lines each. The character ROM has eight dots, and the
  last is repeated for the ninth. Codes from $80 on use the second character socket, which has the same set in inverse.
- **Whose picture the monitor shows** is the machine's business. With Videx's Soft Video Switch the Apple's annunciator 0
  chooses (on is the card's), and the card's program sets it.

## Origin

Our own code. The ports, addresses and character layout are as in MAME's `a2videoterm.cpp` (BSD-3-Clause, R. Belmont).

## Not modelled

The card's own timing: the picture is drawn whole at the end of the Apple's frame, where the card's fields run at their own
60.6 Hz. Nothing in the Apple can tell. The light pen, interlace, and other character sets.

## Tests

`tests/videoterm_tests.cpp`: the ports, the window, the $C800 hand-over, characters, cursor and states. The Apple II's tests
start the card with its own program.

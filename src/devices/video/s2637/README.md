<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Signetics 2637

The Universal Video Interface (UVI) of 1981, with the 512 bytes of memory that are on its bus and the timing of the sync generator that
drives it: 227 clocks to a line, and 262 lines with the 2622 (NTSC, 20 of them the vertical reset) or 312 with the 2621 (PAL, 43 of them).
`tick()` is one clock, which is a dot.

It shows 13 or 26 rows of 16 characters, eight dots wide and eight or sixteen lines tall. 56 characters are its own (`font.h`), eight are
the program's, and a row can be of blocks instead, three by two to a character. Four objects of 8 by 8 dots have the first four of the
program's characters for shapes. Beside that it has a square wave, noise, eight volumes and two pairs of analogue inputs.

- **Memory** at 000h to 0FFh and 200h to 2FFh, its registers at 180h to 1FFh. For 100h to 17Fh it selects the console's keys.
- **Fetches.** It reads the places of the objects as the vertical reset ends, and each row's characters in the line before the row.
  `holds_bus()` is true for such a line, and the processor waits.
- **Colours and sizes** are the program's at once above and below the rows. During the rows they stay what they were.
- **Collisions** are zeros in the two status registers, which reading them and the end of the vertical reset set back to ones.
- **Objects that overlap** let through only the light that both have. `set_inverted()` is the console's gates behind the chip.
- **The analogue inputs** are converted during the picture and can be read in the vertical reset. Outside it they read FFh.
- Half a wave is as many lines as the pitch register says and one more. A pitch of 0 is silence.

`picture()` has 188 dots of each line, those that a television shows, with the characters in the middle.

Sources: Signetics' product brief of 1982; James Jacobs' *Coding Guide* to the Arcadia, which quotes the chip's manual and has
measurements of an Australian console; the schematics of the Emerson Arcadia 2001 and the Palladium; and MAME's `arcadia_v.cpp` and
`arcadia_a.cpp` (GPL-2.0-or-later, Peter Trauner, David Viens) for the characters, the objects' places and the noise's shift register.

That a fetch takes the bus for a line is worked out from the same guide: *3D Bowling* counts 284 of the processor's cycles for a row of 16
lines, which is 15 lines' worth. Where the first dot of a line stands against the television's picture isn't known.

`tests/`: `[s2637]`.

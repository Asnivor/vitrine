<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Bally BASIC programs

`read_bally_prg()` turns a `.prg` file of the Bally Astrocade into the 300 baud tape it was taken from. The file has the
characters that the tape carries: a listing with BASIC's keywords as single characters, then as a rule `:PRINT;RUN`, which
starts the program. BASIC's `:INPUT` reads a tape as if it were typed.

A character is a start bit, eight bits from the lowest up and stop bits, in the Kansas City standard: eight cycles of
2400 Hz for a 1, four of 1200 Hz for a 0. BASIC prints what it loads, so its own recordings leave time for that. Here a
character takes 21 bit times, and a line's end 173.

The layout and the timing are from TOSEC's collection, which has some of the programs both ways: *Arabic Language Quiz*'s
WAV holds its `.prg` byte for byte, a character each 26.4 bit times. In *Cash Register*'s they are 20 or 21 apart, and 175
after each line.

The programs for AstroBASIC's 2000 baud tapes aren't in this form.

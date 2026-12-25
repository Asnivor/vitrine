<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CCE MC-1000 tapes

The MC-1000's (GEM 1000's) recordings: `.cas` files made into the signal for the tape deck, and any signal (a WAV's too)
read back into its file, so that Vitrine knows whether `LOAD` or `TLOAD` reads it. Vitrine's own, from the machine's
ROM (&C137, &C154, &C23A, &C26E) and the recordings in MAME's software list.

**`.cas`** (z88dk's and the Brazilian emulators'): the bytes as they are on the tape: a name of up to 14 bytes that a
carriage return ends early, the start and the end address (low byte first), then the program.

**The signal.** A one is a cycle of 726 us, a zero one of 1451 us. The machine measures only the half in which its
input is high. 4096 ones and 256 zeros come first; from the two it works out how long is long. A byte is a one, its
eight bits from the lowest, and a bit that makes the number of ones odd. Nothing follows the last byte.

**The two commands.** `LOAD` reads a BASIC program, whose name is text. `TLOAD` puts a program at &0100 and starts it
at &0200, whatever its addresses say; the games' names aren't text, by which they are told apart.

`tests/`: a file made into a tape and read back; damaged ones.

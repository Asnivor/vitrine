<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# DSPP

`Dspp`: the 3DO's sound processor, a part of the Clio chip.

- 16-bit words, a 20-bit accumulator, a 16 by 16 multiplier, 1024 words of program.
- The program runs once for each sample and goes to sleep. With AUDLOCK set the converter's clock starts it again, otherwise a count of 568 ticks
  of 25 MHz.
- 13 queues of 8 samples are filled from memory, 4 at a time, and 4 more empty into it. A queue goes over to its "next" block by itself, over and over,
  so a loop needs no help.
- The program sees the processor's words at 000, the queues at 070 (look), 0D0 (how many) and 0F0 (take), its own memory at 100 and again at 200, and
  writes at 300. The last two words there are the left and right samples.

`run(ticks, link)` runs it; `link` reads and writes the machine's memory for the queues. `dac_tick()` is the converter's clock and `take_output()` its next
pair of samples.

Ported from MAME @ db241df3f0 `src/devices/cpu/dspp/` (BSD-3-Clause, Philip Bennett), the version for Clio only, not Bulldog's.

Open:

- The noise word's generator isn't known. Ours is a 17-bit shift register that starts from a fixed value.
- An instruction takes a tick, and one more for each word of operands. That isn't measured.
- The status words of the queues give the depth. Whatever flags the upper bits hold are missing.

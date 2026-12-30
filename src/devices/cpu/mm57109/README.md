<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MM57109

National Semiconductor's number-oriented processor of 1977: a scientific calculator chip whose keys are six-bit
instructions, for computers that had no arithmetic of their own. Netronics' Full BASIC for the ELF II uses it
(`src/cores/elf2/`), and SWTPC's MP-N board.

## Origin

Written for Vitrine from National's data sheet (MM57109 Number-Oriented Processor, 1977). No code was taken.

- `mm57109.h/.cpp`: the chip as a peripheral on a bus, as in the data sheet's figure 13. `write()` puts a word on its
  instruction lines and lets HOLD go; `ready()`, `error()`, `output()` and `strobed()` are its lines. `run()` takes
  cycles of four clocks.
- `decimal.h/.cpp`: the arithmetic, in decimal numbers of eighteen digits kept in whole numbers, so that every computer
  gets the same results.

## What it does

All the stack, memory, arithmetic and function instructions, both notations, number entry with its rules about ENTER, the
error conditions of table VI, and the two words after a reset that it doesn't look at. The times are table V's: the
averages, where the time depends on the numbers.

Not as the real chip, or not known:

- **Accuracy.** The chip calculates with nine digits, and says itself that its eighth is off by up to five. Here the
  results are rounded correctly, so the last digits of a function can differ from a real one's.
- **Errors.** What X holds after one isn't documented. Here it is left alone, or is the largest number after an overflow.
- `IN` and `AIN` take their digits from the same latch as the instructions, since no board here has inputs of its own.
- The branch line pulses on the chip; here `branch()` keeps the last test's result.

## Tests

`tests/mm57109_tests.cpp`: arithmetic, both output formats, each function, the stack and the memory, the tests, the
errors and the times.

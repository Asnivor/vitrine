<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ep128emu tapes (.tap)

The recorder's sound as the emulator ep128emu keeps it. TOSEC's Enterprise tapes are in this format.

- Eight bytes, `02 75 CD 72 1C 44 51 26`.
- Two words of 32 bits, high byte first: the bits in a sample (1, 2, 4 or 8) and the samples in a second (24,000).
- To byte 4095, words that mark places on the tape; `FFFFFFFF` is an unused one. They are not used here.
- The samples. The first of a byte is in its highest bits. With one bit a sample, 6 samples are a half wave of the
  leader's tone, and 4 and 5 are those of the bits.

`read_ep128_tape()` gives one block of pulses, as a CSW gives them, by each sample's highest bit.

## Where it comes from

Written for Vitrine from the files themselves: the header's words and the lengths of the pulses in three games' tapes.
None of ep128emu's code was read.

## Tests

`tests/ep128_tape_tests.cpp`. That EXOS loads a game from one is tested with the core (`src/cores/enterprise/tests/`).

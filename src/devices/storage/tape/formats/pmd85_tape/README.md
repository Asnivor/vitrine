# PMD 85 tapes

`pmd85_tape.h` makes the cassette signal of the PMD 85 family from the files that keep its recordings:

- **`.ptp`**: blocks, each a length in two bytes and its bytes;
- **`.pmd`, `.02b`**: the bytes alone, one block after another. Many files called `.ptp` are really these, so the
  contents tell which it is.

A program is a header block of 63 bytes (16 each of &FF, 0 and &55, then a number, a type, the start, the length less
one, a name of eight characters and a checksum), its body, and any further blocks that its own loader reads. Some dumps
have lost the first &FFs; they are put back.

| | PMD 85, Didaktik Alfa | MAŤO |
|---|---|---|
| Signal | phase encoding at 1200 baud: a 1 is low then high, a 0 high then low | pulses: 302 us (a 0) or 893 us (a 1) high, then 591 us low |
| A byte | a start bit (0), eight bits, the lowest first, two stop bits (1) | a 1, then eight bits, the lowest first |
| A block | after a leader of 1s | after a leader of 0s |

Written for Vitrine; the formats and times are those of GPMD85Emulator (`src/IifTape*.cpp`, `src/TapeBrowser.cpp`,
MIT, Roman Bórik and Martin Bórik). Tests: `tests/pmd85_tape_tests.cpp`, `[pmd85_tape]`.

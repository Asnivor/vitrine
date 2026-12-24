# Ondra tapes

`ondra_tap.h` reads the tape files of the Tesla Ondra SPO 186 and makes their cassette signal.

- **TAP**: the blocks as the ViLi system writes them. A header has the name, the block's number, its length and a sum;
  up to 1024 bytes and their sum follow. Some files have a line's end after each part.
- **BIN** (OndraSD, a card reader made for the machine): pieces of memory with their addresses, then where the program
  starts. A ViLi program file has the same contents, so a BIN is cut into blocks and played as a TAP.
- A bit is a half wave of its own level and one of the other, 2500 bits a second. A byte has one bit before its eight,
  the opposite of the lowest.

Tesla's own system (MIKOS) writes other blocks; its tapes are kept as recordings (WAV, CSW).

Written for Vitrine from TAPs and the ViLi ROM. The lengths of the leader and gaps are those of omikron88's Ondra
emulator (GPL-3.0-or-later). Tests: `tests/ondra_tap_tests.cpp`, `[ondra_tap]`.

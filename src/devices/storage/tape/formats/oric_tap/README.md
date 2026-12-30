# The Oric's .TAP

`oric_tap.{h,cpp}`: the Oric's tape image, as the Oric core reads it (`read_oric_tap`).

- **The image** holds the bytes CSAVE writes, without the signal: for each file a run of `&16` sync bytes,
  `&24`, a 9-byte header (the type, the autorun flag, the end and start addresses, high byte first), the
  name and its 0, then the program's end - start + 1 bytes. `parse_oric_tap` finds the files.
- **The signal** is rebuilt as BASIC 1.0 and 1.1's own CSAVE writes it (the ROM's `E65E`-`E6C8` in 1.1,
  read with a disassembler): T1 free-running on PB7, its latch `&D0` or `&1A0` (210 or 418 us a half-cycle).
  - A bit is a short half-cycle and then a short one (1) or a long one (0).
  - A byte is a 0 start bit, eight data bits from bit 0, an odd parity bit and three 1 stop bits, after one
    more short half-cycle (the ROM's wait for T1 at the start of each byte).
  - Each file has half a second of silence and CSAVE's 259 sync bytes before it, the six half-cycles of the
    ROM's 1.28 ms pause between its header and its program, and a second of silence after it.
  - The slow encoding (CSAVE ,S: 16 or 8 half-cycles a bit) isn't recorded in a .TAP; a .TAP plays in the
    fast one, as every emulator plays it. A WAV or CSW of a slow tape plays as recorded.
- Each file is one block (`TapeBlockType::OricData`), named by its file name and its type and addresses.

## Where it comes from

Written for Vitrine from the ROM's own tape routines and the format as Oricutron, MAME (`oric_tap.cpp`,
after Fabrice Frances's tap2wav) and the Oric community describe it. MAME's waveform (4,800 Hz samples,
four stop bits) is not used: the ROM's timings are.

Tests: `src/cores/oric/tests/` (the parser, and tapes loading through the ROM).
Unit tests: `src/devices/storage/tape/formats/oric_tap/tests/oric_tap_tests.cpp`.

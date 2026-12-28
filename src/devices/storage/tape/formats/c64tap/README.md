# C64 TAP, and the Commodore KERNAL's tape format

- **`c64tap_format.cpp`:** the TAP image (`read_c64_tap`, declared in `../tape_formats.h`). Its header is
  "C64-TAPE-RAW", then the version, the platform, the video standard and the data's length.
  - The data is a byte a pulse: the time between two falling edges of the datasette's read line, in units
    of 8 cycles.
  - A 0 is an overflow. In version 0 that means 2048 cycles; in version 1 the next three bytes give the
    cycles.
  - Version 2 (the C16's) gives half pulses, which are paired.
  - Pulses are scaled by time when the image was recorded at another machine's clock: the header's video
    standard gives the C64's clock, and its platform byte 1 (the VIC-20's) the VIC-20's (1108405 Hz PAL,
    1022727 Hz NTSC).
  - As a deck's blocks, each pulse is its falling edge, then the line low for half the pulse and high for
    the rest. The T-states are chosen so that the deck's scaling (cpu_hz / 3.5 MHz) gives each half back to
    the cycle.
  - A new block starts at each gap of a tenth of a second or more, and the gap itself is shown as a pause.
- **`cbm_tape.{h,cpp}`:** the KERNAL's own format, as pulses:
  - **Encoding** a file as SAVE writes it: header and data records, each twice, with their leaders,
    countdowns, check bits and checksums. Vitrine uses it to load a PRG or T64 through the C64's own LOAD.
  - **Decoding** a tape's records, to name its blocks in the tape panel.

## Where it comes from

Vitrine's own code, from the format's public descriptions:
- the TAP format as documented with VICE and the C64 tape tools;
- the KERNAL's pulse encoding and record layout as the C64 tape-format write-ups describe them (Luigi Di
  Fraia's "C64 tape format" analysis, the C64 KERNAL disassemblies).

No code is taken from either. Tests: `src/devices/storage/tape/formats/c64tap/tests/c64tap_tests.cpp`.

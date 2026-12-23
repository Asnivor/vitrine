<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Exidy Sorcerer tape files

`.tape` (and `.tap`): the bytes the Sorcerer's monitor and BASIC send to the tape, without any timing.

| Part | Bytes |
|---|---|
| Leader | about 100 zeros, then `01` |
| Header | name (5), `55`, type, length, load address, start address (words), 3 spare; then its check |
| Leader | about 100 zeros, then `01` |
| Data | blocks of 256 bytes, the last one shorter, each followed by its check |

The check starts at 0 and becomes `NOT (byte - check)` for each byte.

`sorcerer_tape_files` gives the files, with the blocks whose check is wrong counted. `read_sorcerer_tape` makes the signal
for the deck: the cassette interface's tone at 1200 baud, where a bit takes 16 ticks of 110 CPU cycles and the tone never
jumps between bits. A 1 changes level a quarter and three quarters of the way through, a 0 in the middle. Each byte has a
start bit, eight data bits from the lowest, and two stop bits. Three and a half seconds of ones come before each
file: the monitor starts the motor and doesn't listen for the first 3.2.

## Where it comes from

Vitrine's own, worked out from the tapes in TOSEC and the signal in `docs/sorcerer.md`. All 27 `.tape` files there read; two
of them, which TOSEC marks as bad dumps, have a few wrong blocks or stray bytes at the start.

## Who uses it

The Sorcerer core's tape slot, and the media library's tape reader.

## Tests

`tests/sorcerer_tape_tests.cpp`: files made in the test, damaged and cut short ones, and the signal turned back into bytes.
The core's tests load one through the monitor.

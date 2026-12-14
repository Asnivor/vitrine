# Tape deck

## Holds

- `tape_deck.h`: `TapeHost` and `TapeDeck`, the transport, pulse timing, block navigation, recording and savestate interfaces.
- `tape_deck.cpp`: transport timing, EAR signal generation, tape recording and state synchronisation.

## Used by

The deck is used by amstradcpc, apple2, aquarius, atari800, atom, bbcmicro, c128, c16, c64, cgenie, dragon, enterprise,
jupace, lynx, m5, msx, mtx, mz, oric, samcoupe, sorcerer, svi, trs80, vic20, vtech and zxspectrum.

## Where it comes from

`tape_deck.h` and `tape_deck.cpp` are ported from BizHawk's
`src/BizHawk.Emulation.Cores/Tapes/TapeDeck.cs`; `tape_deck.h` also derives `ITapeHost.cs`.

## Tests

Tape deck behaviour is covered by `src/devices/storage/tape/tests/tape_tests.cpp` (`[tape]`),
`c64tap_tests.cpp` (`[tape][c64tap]`) and `wavpack_tests.cpp` (`[tape][wavpack]`). The suite covers playback,
transport state, recording, TZX and CAS decoding, C64 TAP timing and real local tapes.

# An IBM PC's cassette files

The 5150 and the PCjr save files to tape, and so do the Poisk and the Elektronika MS 1502. This reads a file's name and
kind from the signal, so that the game shelf knows what to type.

- A 1 is a cycle of 1 ms, a 0 one of 0.5 ms, the highest bit first.
- A block starts with 256 bytes of FF, a 0 and the byte 16.
- A file's first block is its header: A5, a name of eight letters, and the kind.

| Kind | File |
|---|---|
| 80, A0 | BASIC, plain or protected |
| 40 | BASIC as text |
| 01 | Memory, saved by BSAVE |
| 00 | Data |

Written for Vitrine from IBM's Technical Reference and tapes saved by the emulated machines. The users are
`src/host/typing/loading.cpp`'s rows for the Poisk.

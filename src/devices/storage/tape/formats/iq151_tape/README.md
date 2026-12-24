# IQ 151 tapes

`iq151_tape.h` makes the cassette signal of ZPA's IQ 151 from a text, and reads the machine code in one. The machine
keeps nothing but text on tape: a BASIC program as it is listed, and machine code as Intel hex. Its files are therefore
plain text files (`.bas`, `.hex`, `.txt`, `.mon`).

- A bit is one wave of 1 kHz, whose phase says what it is. A character is a start bit, seven bits from the lowest,
  inverted, and a stop bit.
- The leader is two seconds long, and half a second follows each line, in which the machine works on it.

Written for Vitrine from the monitor ROM's routine (&F56B) and the main board's schematic. The lengths of the leader and
the pauses are those of jIQ151's own converter (GPL-3.0, no code taken). Tests: `tests/iq151_tape_tests.cpp`,
`[iq151_tape]`.

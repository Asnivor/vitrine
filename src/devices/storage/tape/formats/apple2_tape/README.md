# Apple II cassettes: the records on a recording

Reads the records off a recording of an Apple II cassette (`.wav`, `.csw`), so that Vitrine can tell what is on it and type
the command that loads it (`src/host/typing/apple2_tapes.cpp`). The machine itself reads no records: its ROM listens to
the signal.

- A record is ten seconds or so of tone (half waves of 650 us), a short sync wave, then the bytes, highest bit first: a wave
  of 500 us is a 0 and one of 1000 us a 1. Its last byte is the exclusive or of the others, begun at &FF.
- Integer BASIC's SAVE writes a record of two bytes, the program's length, and then the program. Applesoft's writes three
  (the third's top bit makes the program run as soon as it has loaded). The monitor's `W` writes one record of memory, with
  nothing to say where it belongs.
- `read_apple2_wav` turns a WAV into the signal that the machine gets, for both. The machine's own input changes with the
  smallest crossing of the middle; `read_wav` wants more, for noisy tapes. When a record comes out spoilt, two other ways are
  tried (`kFineWav`, `kWavSlope`), and the one with the most whole records is taken. Worn tapes need them: a 0's wave is weak
  beside a 1's, and may lie wholly above or below the middle (Personal Software's *MicroChess 2.0*).
- The last bit's second half can go on into the silence after it, so its first half alone tells which it is.
- `Apple2TapeRecord::start` and `end` are when the record's bytes begin and end, from the start of the tape, in the tape
  formats' 3.5 MHz clock.
- A record with a wrong sum is kept and marked: real recordings have a spoilt byte here and there, and what kind of tape it
  is can still be told.

Written for Vitrine from the Apple II Reference Manual's description of the cassette interface. Tests: `tests/`.

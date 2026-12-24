# H8T

The cassettes of Heath's H8 and H88 as the characters on them, which `read_h8t` turns into the signal the interfaces make:
the Kansas City standard at 300 baud with one stop bit, after a second of leader.

A record on such a tape is 32 characters of 16h, 02h, a type byte (bit 7 for the file's last record) and a sequence number,
the length in two bytes, the data, and a check in two bytes, as Heath's PAM-8 and MTR-88 monitors write it.

Written for Vitrine from the monitors' own tape routines (disassembled) and the tapes in circulation. That an image is the
bare characters, and the leader's length, are from MAME's `src/lib/formats/h8_cas.cpp` (BSD-3-Clause, Robbbert and Mark
Garlanger), used as a description; no code was taken.

The tests check the signature and that the signal gives the characters back.

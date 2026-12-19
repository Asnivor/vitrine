<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Robotron KC 85 cassette images

MAME's `src/lib/formats/kc_cas.cpp` (BSD-3-Clause, Sandro Ronco), read to build the same records and
waveform in Vitrine's pulse-period units.

The KC 85 stores a tape as 128-byte records. Each record is sent as a block id, 128 data bytes and an
8-bit checksum; a byte is eight bits least significant first, a 1 bit one full cycle of 3412 T-states
(about 1025 Hz), a 0 bit one of 1826 T-states (about 1917 Hz), and a 6428-T-state cycle separates the
bytes. This is the waveform CAOS itself records (measured from a CSAVE on the KC 85/3); MAME's
kc_cas.cpp uses 1200/2400/600 Hz, and its 2400 Hz half-cycles are short enough that an edge can land
while CAOS is clearing its edge counter. A record starts with 200 cycles of pilot tone (the 1-bit
cycle); the tape starts with a second of silence and 8000 pilot cycles and ends with a separator and
a second of silence.

| Format | Layout |
|---|---|
| `.kcc`, `.kcb` | Raw records. The id counts from 1; the last record carries 0xFF. The checksum is computed from the 128 data bytes. |
| `.tap` | A 16-byte header (the `KC-TAPE by AF` signature starts at byte 1), then `[id][128 data]` records. Several files may follow each other, each with its own 16-byte header; it is skipped after a record whose id is 0xFF when the next byte is C3 or 4B, and 0.1 s of silence is inserted. |
| `.tp2`, `.853`, `.854`, `.855` | A 16-byte header starting `KC85`, then `[id][128 data][checksum]` records; the checksum byte is taken from the image. |
| `.kcm` | As `.tp2` without the header. |
| `.sss` | The raw data missing the first 11 bytes of its header; the header (`D3 D3 D3 20...`, the name byte at index 3 set to `A`) is rebuilt and the result read as `.kcc`. |

The reader emits one deck block per 128-byte record, with the waveform as periods in 3.5 MHz
T-states. The record's bytes are kept in the block for the loader and the tape panel. MAME's single
global image size is passed per call here.

Not done: writing a `.kcc` image back from a recording; recordings are exported as CSW through the
shared tape writer.

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Samsung SPC-1000 tapes

The tapes of the Samsung SPC-1000 and SPC-1500, as blocks for the tape deck and as files for the media tool. Vitrine's
own, written from the SPC-1000's ROM: what it records at &00CE, &03CB and &0422 and how it reads it back at &014C.

| File | What it holds |
|---|---|
| `.tap` | the tape's bits as text, a `0` or a `1` each |
| `.cas` | 16 bytes, `SPC-1000.CASfmt `, then the same bits packed, the highest first |
| `.spc` | one program without a tape round it (z88dk makes them): the ROM's heading of 128 bytes, then the bytes |

The first two are described by MAME's `src/lib/formats/spc1000_cas.cpp` (BSD-3-Clause, Robbbert), which was read for
them; no code was taken.

**The signal.** A bit is a low and a high half wave, short for a 0 (229 and 236 us) and long for a 1 (439 and 447 us);
the ROM looks 315 us after the rise. A record is a tone of zeros (22000 before a heading, 11000 before a program), then
40 ones and 40 zeros (20 and 20 before a program) and a one; each byte follows a one, its highest bit first; the number
of ones in all of them comes last, in two bytes. The ROM writes every record twice, 256 zeros between them.

**The heading:** a type (2 is BASIC), the name in 17 bytes, the length, the load address and the start address, then a
remark.

`tests/`: a program made into a tape and read back, in all three forms; damaged files.

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# A tape as a recording

For machines whose tape has two tracks that do different things, as the Sega AI Computer's does: speech on one and data
on the other. `TapeRecording` gives both tracks' samples at any time, from a FLAC file or a WAV of plain samples. The
file stays as it is in memory (some are 140 MB) and is decoded a block at a time.

- The FLAC reader is Vitrine's own (`src/common/flac.h`), from RFC 9639. It finds the blocks by their marks, checks and numbers when the
  file is opened, so that it can start anywhere. Everything is in integers, and reading allocates nothing. It doesn't
  check the blocks' CRC-16 or the MD5; a block that can't be decoded is silent.
- A 32-bit file whose tracks are written as a difference can't be read.

The machines whose tapes are only data use `formats/wav`, which turns a recording into pulses. They get a FLAC or AIFF recording as a
WAV: `src/common/archive_reader.h` opens it as if it were an archive with that WAV in it.

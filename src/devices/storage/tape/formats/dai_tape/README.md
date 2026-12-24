<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DAI tape files (`.dai`)

The files of the DAI Personal Computer's cassettes as bytes: a type, the name and two parts, each part with its length
and checks. `dai_tape_files()` reads them and `read_dai_tape()` makes the signal the machine's ROM would write.

Sources: the ROM's own cassette routines, whose delay loops give the times, and the files of the DAI collection at
electrickery.nl. Written for Vitrine.

Users: the DAI's core (`src/cores/dai/`) and the media tool.

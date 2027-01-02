<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Poly-88

The `poly88` core, in `poly88.cpp`: the shared 8080, an `AsciiKeyboard`, the Video Terminal Interface's picture drawn
from its kilobyte of memory, and the cassette's 8251 as far as tapes of characters (`.cas`) need it. `character_tape.h` is the tape and its recorder. After MAME's
`poly88.cpp`, `poly88_m.cpp` and `polyvti.cpp` (BSD-3-Clause). The Poly-8813 is the same core with
the disk controller of `devices/storage/floppy/controllers/poly_mini`. See `docs/poly88.md`.

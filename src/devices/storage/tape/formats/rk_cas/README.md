<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Radio-86RK family RK cassette formats

The `.rk`, `.rkr`, `.gam`, `.rk8`, `.rkm`, `.rka`, `.rku`, `.rks`, `.rko`, `.rkp`, `.g16` and `.pki`
tape images of the Radio-86RK family (MAME's `rk_cas.cpp`).

## Where it comes from

Ported from MAME's `src/lib/formats/rk_cas.cpp` (BSD-3-Clause, Miodrag Milanovic): the 256-byte zero
header, the `&E6` sync byte of the RK variants, and the 20, 22 and 60-sample half-bits at 44 kHz (high
then low for a 1, low then high for a 0, most significant bit first). The GAM variants omit the sync
byte. The licence and origin are in `licenses/MAME-radio86-BSD-3-Clause.txt` and
`THIRD-PARTY-NOTICES.md`.

Changed from MAME: the sample runs are converted to pulse periods in 3.5 MHz T-states with a running
remainder (the shared `TapeDeck`'s unit); the image's bytes are kept in the block's `data` for loader
acceleration. `read_rk_cas` takes the format the core chooses from the file's extension.

## Tests

`tests/rk_cas_tests.cpp`: the sync byte and bit order of an RK image, the GAM variant without it, the
22- and 60-sample half-bits, and the total length against the sample count.

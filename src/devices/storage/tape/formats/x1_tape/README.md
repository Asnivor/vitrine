<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Sharp X1 tapes

The X1's `.tap` (packed samples) and `.cas` (runs of the signal), as blocks for the tape deck. From MAME's `x1_tap.cpp`
(BSD-3-Clause); it was `src/cores/x1/cassette.cpp`. Tests are in `src/devices/storage/tape/formats/x1_tape/tests/x1_tape_tests.cpp`, with the core's tests and
`tests/unit/media/small_tape_tests.cpp` also covering loading.

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SF.F96364 (EF9364)

Thomson-CSF's controller for a page of 16 rows of 64 characters on a television, used by the Transam Triton and other
machines of the end of the 1970s. It takes characters and eight cursor commands, and scrolls by itself.

- Origin: MAME `src/devices/video/ef9364.cpp` (BSD-3-Clause, Jean-Francois DEL NERO), rewritten. MAME moves the text up in
  the RAM to scroll it; here the start of the picture moves instead, as in the chip, which matters to a program that
  reads or writes the RAM directly. That erasing the page puts the start back is assumed.
- A command is done at once; the chip takes 8.3 ms to erase a row and 132 ms for a page.
- The text's RAM is the machine's, and so is the character generator: the machine draws the picture from `address()` and
  `cursor_at()`.
- Tests: `tests/sff96364_tests.cpp` (`[sff96364]`).

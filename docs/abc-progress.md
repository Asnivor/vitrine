<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Luxor ABC: progress

Working notes for the ABC 80 and ABC 800 cores, removed when they are done.

- Everything is written. The first build (24 December) booted every model; checked by hand on it: both ABC 80 tapes in real
  time, STACKER, ABCBOOK and HIRESINV as `.bac` files, the 800's dots in colour, sound, determinism, speed (180 to 570
  pictures a second).
- Put right after it, and to be checked on the next build: the ABC 80's tapes accelerated, an ABC 800 recording (RTS), every
  disk (the DMA's reset command), the 800 C's cursor, punctuation typed by the loading scripts.
- Then: a disk of each kind on each model, CP/M on the 806, the loading scripts' waits, section 8 of `docs/abc80.md` and
  `docs/abc800.md` and "not built or run yet" in their section 1, the two rows of `docs/core-audit.md`.
- Assumed, to be watched: the ABC 80's É and Ctrl codes, the "FEL" text and "ABC80" prompt in the tests, the motor bit;
  the 800 C's dots beside its characters; `FGCTL 3` and `FGFILL 100,100,3` in the test.

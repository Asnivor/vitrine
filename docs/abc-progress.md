<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Luxor ABC: progress

Working notes for the ABC 80 and ABC 800 cores, removed when they are done.

- Everything is written: both cores, the disk units, the clock, the disks' orders and filing system, loading scripts,
  cards, documents and tests. **Nothing has been compiled or run.**
- To do with the first build: put the errors right; boot each model; a tape, a disk and a program on each; look at the
  pictures; the speed. Then set the loading scripts' waits (`~150` to `~300`), fill in section 8 of `docs/abc80.md` and
  `docs/abc800.md`, take "not built or run yet" out of their section 1, and check the two rows of `docs/core-audit.md`
  ("all" is a claim until the tests have passed).
- Assumed, to be watched: the ABC 80's É and Ctrl codes, the "FEL" text and "ABC80" prompt in the tests, the motor bit;
  the 800 C's dots beside its characters; `FGCTL 3` and `FGFILL 100,100,3` in the test.

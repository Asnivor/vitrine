<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple IIGS: progress log

Branch `cl/apple2gs`. The design, the software table and what is left out are in [apple2gs.md](apple2gs.md); this is the
state of the work.

## Plan

- [x] W65C816S in `devices/cpu/w65816`: every SingleStepTests case passes (5,080,400), with the disassembler and the
      program tests
- [x] Design document `docs/apple2gs.md`
- [x] M50740/M50741 microcontroller, ES5503, IWM with 5.25" and 3.5" drives, 3.5" images, Z8530, clock
- [x] The machine: memory, clocks, interrupts, video
- [x] ADB with its microcontroller, keyboard, mouse, clock and battery RAM
- [x] Media: 5.25-inch, 3.5-inch, SmartPort hard disk, all written back
- [x] Sound, SCC, joystick
- [x] Software table, tests, cards, on-screen keyboard, bezel, documents

## At the merge

- The IWM (`iwm_gs`) and the Z8530 (`z8530gs`) are to be joined with the Macintosh core's.
- `CoreFactory::parts()` came to main after this branch was cut: the core needs its rows.

## Open

- Street Sports Soccer on ROM 03 stops with error `$0301`; it runs on ROM 01.
- `344s0047.bin`, the Mega II's eight-language character ROM, is not local. The US set stands in.
- The older `apple2` core draws hi-res colours a quarter turn out (`HCOLOR=1` orange, not green). This core's are right.

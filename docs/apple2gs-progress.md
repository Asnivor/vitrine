<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple IIGS: progress log

Branch `cl/apple2gs`. The design is in [apple2gs.md](apple2gs.md); this is the state of the work.

## Plan

- [x] W65C816S in `devices/cpu/w65816`: every SingleStepTests case passes (5,080,400), with the disassembler and the
      program tests
- [ ] Design document `docs/apple2gs.md`
- [x] M50740/M50741 microcontroller, ES5503, IWM with 5.25" and 3.5" drives, 3.5" images, Z8530, clock
- [ ] The machine: memory, clocks, interrupts, video; ROM 01 to the Monitor
- [ ] ADB with its microcontroller, keyboard, mouse, clock and battery RAM
- [ ] Media: 5.25-inch, 3.5-inch, SmartPort hard disk
- [ ] Sound, SCC, joystick
- [ ] Software table, tests, UI, cards, final docs

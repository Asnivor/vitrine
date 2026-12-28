<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Mattel Intellivision

| File | |
|---|---|
| `intellivision.cpp` | the machine: memory, a frame's bus requests, the Intellivoice, the Entertainment Computer System, models and settings |
| `cartridge.*` | where a cartridge's ROMs go: a table of the published ones, `.cfg`, the Intellicart's `.rom`, sets of files named by their addresses |
| `controls.*` | the hand controllers, the computer's keyboard and synthesizer, and their default keys |

From BizHawk's Intellivision (MIT) and MAME's driver (BSD-3-Clause); each file's header says what it took. The STIC is
`src/devices/video/ay38900`, the processor `src/devices/cpu/cp1610`, the sound `ay3891x` and `sp0256`.

See `docs/intellivision.md`. Tests: `tests/intellivision_tests.cpp` (`[intellivision]`) and `tests/roms/intellivision`.

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The single-board computers: progress

A working note, removed when the branch is finished. Branch `cl/boards`.

| Part | State |
|---|---|
| Devices: `scmp`, `s2650`, `mos6530`, `ins8154`, `dl1416`, `memory_image`, `kim_tape` | written with tests, registered, not built yet |
| Shared board part (`src/cores/boards/{drawing,panel,board_machine}`) | written; the "Display" memory domain gives each digit's segments, or the AIM 65's characters |
| Cores `kim1`, `sym1`, `aim65`, `tec1`, `pmi80`, `lc80`, `mk14`, `instructor50` | first stage written with tests, registered, not built yet |
| File types, shelf folders, on-screen keyboards' looks, notices | written |
| ROMs and software | in `tests/data/local/firmware/<core>` and `tests/data/local/boards` of the main folder |
| Typed loading (`board_command`), docs, model cards, test ROMs in `tests/roms/<core>` | written; digests and checks need a build |
| Pictures looked at, sound, speed, real software | to do after the first build |

To check on a running build: the SYM-1's pad against a photograph, the AIM 65's printer timing, the PMI-80's EX, the LC 80's tape.

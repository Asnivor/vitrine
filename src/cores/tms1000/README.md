<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Games on the TMS1000

Simon, Merlin, Coleco's football and others. What it does, how it was checked and what is open is in
[`docs/tms1000.md`](../../../docs/tms1000.md).

| File | Contents |
|---|---|
| `tms1000.h/.cpp` | The machine around the processor, its firmware and the factory |
| `tms1000_debug.h` | The debugger's services over the processor |
| `games/` | A table for each game: its chip and files, how it is wired, its lights and buttons, and its case; `faces.*` draws the cases that are tables too |
| `tests/` | `[tms1000]` with the games' own programs, which are local |

The processor is `src/devices/cpu/tms1000/`, and what every game with lights has in common is `src/cores/handhelds/`.

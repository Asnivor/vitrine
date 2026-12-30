<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# VTech Game Machine and 4 in 1

What they do, how it was checked and what is open is in [`docs/gamemachine.md`](../../../docs/gamemachine.md).

| File | Contents |
|---|---|
| `gamemachine.h/.cpp` | The chip's ports and the factory |
| `games.h/.cpp` | The two machines: display, keys, case |
| `voice.h` | The table-top one's sound circuit |
| `tests/` | `[gamemachine]` |

The processor is `src/devices/cpu/f8/`, its timer `src/devices/io/mk3870_timer/`, and the picture and keys are those of
`src/cores/handhelds/`.

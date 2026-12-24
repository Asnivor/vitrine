# Apple III

The Apple III of 1980 and the III Plus of 1983. What they do, how they were checked and what is open is in
[`docs/apple3.md`](../../../docs/apple3.md).

| File | Contents |
|---|---|
| `apple3.h/.cpp` | The machine: the clock's cells, the devices' addresses, the VIAs' pins, sound, settings and the factory |
| `memory.h/.cpp` | The banks, the zero page and stack that move, and the X bytes |
| `video.h/.cpp` | Text and graphics, the characters in RAM; an Apple II's modes through `cores/apple2/video` |
| `keyboard.h/.cpp` | Both keyboards and their encoder |
| `game_port.h/.cpp` | Two joysticks through the board's analogue converter |
| `disk_drives.h/.cpp` | The Disk II controller on the board, with up to four drives |
| `tests/` | `[apple3]`; those with a disk need the firmware and the local disks |

The memory, the video modes, the keyboard's codes and the converter are ported from MAME's driver (Nathan Woods and
R. Belmont, BSD-3-Clause: `licenses/MAME-apple3-BSD-3-Clause.txt`). The timing in cells is Vitrine's own.

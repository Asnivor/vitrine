# Luxor ABC 800, 802 and 806

The successors of the ABC 80, from 1981. What they do, how they were checked and what is open is in
[`docs/abc800.md`](../../../docs/abc800.md).

| File | Contents |
|---|---|
| `abc800.h/.cpp` | The machines: memory, ports, timers, serial chips, tape, disk units, settings and the factory |
| `keyboard.h/.cpp` | The ABC 800's keyboard and the ABC 77, each run by its own processor and ROM |
| `video.h/.cpp` | The four pictures: the characters of each model and the high resolution dots |
| `tests/` | `[abc800]`; most need the firmware and the media in `tests/data/local` |

Ported in part from MAME's drivers (BSD-3-Clause, Curt Coder). The disk units are in `cores/shared/luxor_drives` and
`devices/storage/drives/luxor_55_21046`, the ABC 806's clock in `devices/io/e0516`.

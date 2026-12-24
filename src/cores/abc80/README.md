# Luxor ABC 80

The Swedish home, school and office computer of 1978. What it does, how it was checked and what is open is in
[`docs/abc80.md`](../../../docs/abc80.md).

| File | Contents |
|---|---|
| `abc80.h/.cpp` | The machine: memory, ports, PIO, sound, tape, disk units, the TKN80 card, settings and the factory |
| `keyboard.h/.cpp` | The keyboard: its rows and legends, the codes it sends, the strobe and the repeat |
| `video.h/.cpp` | The picture, from the counters' and attributes' PROMs |
| `tests/` | `[abc80]`; most need the firmware and the media in `tests/data/local` |

Ported in part from MAME's driver (BSD-3-Clause, Curt Coder). The disk units are in `cores/shared/luxor_drives` and
`devices/storage/drives/luxor_55_21046`.

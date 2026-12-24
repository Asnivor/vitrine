# Triumph-Adler alphaTronic PC

The German home and office computer of 1983. What it does, how it was checked and what is open is in
[`docs/alphatronic.md`](../../../docs/alphatronic.md).

| File | Contents |
|---|---|
| `alphatronic.h/.cpp` | The machine: memory, ports, interrupts, disks, cartridge, settings and the factory |
| `video.h/.cpp` | The picture: characters with their colours, and BiCom's graphics |
| `tape_line.h/.cpp` | The logic between the recorder and the 8251 |
| `keyboard.h/.cpp` | The matrix, the rows and the legends of each country's keyboard |
| `tests/` | `[alphatronic]`; most need the firmware and local media |

The CRTC's counters are in `src/cores/shared/text_crtc.h`, the drives in `src/cores/shared/disk_station.h`.

The wiring follows the machine's ROMs and MAME's driver (BSD-3-Clause, Robbbert and Dirk Best). No code was taken from
it.

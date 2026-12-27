# Psion Series 3 and its relatives

Psion's 16-bit computers with EPOC: the MC laptops, the HCs, the Series 3 to 3mx, Acorn's Pocket Books, the Siena and the
Workabouts. What the core does, how it was checked and what is open is in [`docs/psion3.md`](../../../docs/psion3.md).

| File | Contents |
|---|---|
| `psion3.h/.cpp` | The machine: the processor's side, the clock, sound, picture, settings and the factory |
| `models.h/.cpp` | The 17 models, the versions of their ROMs and the disks that came with some |
| `chip_set.h` | What both chip sets share: pages of memory, the serial bus's controller, a timer, the memory's guard |
| `asic12.h/.cpp` | ASIC1 and ASIC2, the first machines' chips |
| `asic9.h/.cpp` | ASIC9, the later machines' one chip |
| `serial_bus.h/.cpp` | Psion's serial bus, Solid State Disks with their drive, and the power supply's converter |
| `disk_slot.h/.cpp` | A door for disks that come as files, which keep what is written to them |
| `keyboard.h/.cpp` | The eleven keyboards |
| `tests/` | `[psion3]`; those marked `[local]` need the firmware |

The chips' registers, the serial bus and the keys' places come from MAME (BSD-3-Clause, Nigel Barnes). The processors are
[`devices/cpu/i8086`](../../devices/cpu/i8086/README.md) and its V30, the tone dialler is
[`devices/sound/pcd3311`](../../devices/sound/pcd3311/README.md).

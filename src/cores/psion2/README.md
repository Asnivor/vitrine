# Psion Organisers

Psion's pocket computers: the Organiser of 1984 and the Organiser II of 1986 to 1989. What the core does, how it was checked
and what is open is in [`docs/psion.md`](../../../docs/psion.md).

| File | Contents |
|---|---|
| `psion2.h/.cpp` | The machine: both address maps, ports, power, picture, settings and the factory |
| `models.h/.cpp` | The six models, the 32 versions of their ROMs and the two character generators |
| `control_chip.h/.cpp` | The gate array's counter: the seconds, the keyboard's rows and the wake-up |
| `keyboard.h/.cpp` | The 36 keys of both generations |
| `pack_slot.h/.cpp` | A slot for Datapaks that come as files, which keep what is written to them |
| `tests/` | `[psion2]`; those marked `[local]` need the firmware |

The address map of the first model, the banks and the keys' places come from MAME's `psion.cpp` (BSD-3-Clause, Sandro
Ronco). The Datapaks are [`devices/storage/cartridge/psion_datapack`](../../devices/storage/cartridge/psion_datapack/README.md),
the display is [`devices/video/hd44780`](../../devices/video/hd44780/README.md) and the processor
[`devices/cpu/m6801`](../../devices/cpu/m6801/README.md).

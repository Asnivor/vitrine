# Altair 8800 and IMSAI 8080

The front-panel computers of 1975 and 1976, with a serial terminal and 8-inch disks. What they do, how it was checked and
what is open is in [`docs/altair.md`](../../../docs/altair.md).

| File | Contents |
|---|---|
| `altair.h/.cpp` | The models, settings, firmware and the factory |
| `s100_machine.h/.cpp` | The computer: 8080, memory, ports, the front panel's work |
| `front_panel.h/.cpp` | The panel's lamps and switches |
| `acia_port.h/.cpp` | The 88-2SIO's lines to the terminal (the SIO-2's are `UsartPort` in `src/cores/shared/`) |
| `disk_drives.h/.cpp` | Four drives on the 88-DCDD or the FIF, as media slots |
| `tests/` | `[altair]`; they need the firmware, and most of them disks and programs |

The terminal is `H19Console` in `src/cores/shared/`. MAME's drivers (BSD-3-Clause) were read for the port maps; no code was
taken from them.

Our own test ROMs (no firmware needed) are in `tests/roms/altair`: one for each machine, on the terminal's ROM from `tests/roms/heathkit`.

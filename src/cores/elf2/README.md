# ELF II

Netronics' board of 1977, from the bare 256 bytes keyed in with switches to the Giant Board, 60K and a typewriter keyboard. What it does, how it was checked and what is open is in
[`docs/elf2.md`](../../../docs/elf2.md).

| File | Contents |
|---|---|
| `elf2.h/.cpp` | The machine: memory, ports, picture, sound, media, settings and the factory |
| `full_basic.h/.cpp` | The Full BASIC and Math board: its ROM, calculator chip, serial line and terminal |
| `tests/` | `[elf2]`; most need the firmware |

The wiring follows MAME's driver (BSD-3-Clause, Curt Coder). No code was taken from it. The parts the CDP1802 machines
share are in [`src/cores/shared`](../shared/README.md) and `src/devices`.

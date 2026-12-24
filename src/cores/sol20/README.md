# Sol-20

Processor Technology's Sol Terminal Computer of 1976. What it does, how it was checked and what is open is in
[`docs/sol20.md`](../../../docs/sol20.md).

| File | Contents |
|---|---|
| `sol20.h/.cpp` | The machine: memory, ports, restart logic, cassettes, picture, media, settings and the factory |
| `keyboard.h/.cpp` | The keyboard and its pad in their real rows, with the latching keys and REPEAT |
| `tests/` | `[sol20]`; they need the firmware, and some of them tapes |

The hardware follows MAME's Sol-20 driver (BSD-3-Clause). No code was taken from it.

Our own test ROMs (no firmware needed) are in `tests/roms/sol20`: the RAM, the display with its scroll register, the interfaces' speeds, the loudspeaker and the keyboard.

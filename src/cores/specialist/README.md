# Specialist

The Soviet home-built computer of 1985, its factory-built relative the Lik, the Specialist M and the Specialist MX. What
it does, how it was checked and what is open is in [`docs/specialist.md`](../../../docs/specialist.md).

| File | Contents |
|---|---|
| `specialist.h/.cpp` | The machine: memory, ports, picture, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The keyboard's twelve by six contacts, read from either side, in its original and MX rows |
| `tests/` | `[specialist]`; they need the firmware |

The memory maps, colours and disk wiring follow MAME's Specialist driver (BSD-3-Clause) and Emu80 (GPL-3.0-or-later),
checked against what the ROMs do. No code was taken from either.

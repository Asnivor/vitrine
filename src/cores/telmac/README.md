# Telmac

Telercas's Telmac 1800 and Telmac 2000 and the Oscom Nano, Finnish relatives of the COSMAC VIP. What it does, how it was checked and what is open is in
[`docs/telmac.md`](../../../docs/telmac.md).

| File | Contents |
|---|---|
| `telmac.h/.cpp` | The machine: memory, ports, picture, sound, media, settings and the factory |
| `tests/` | `[telmac]`; most need the firmware |

The wiring follows MAME's driver (BSD-3-Clause, Curt Coder). No code was taken from it. The parts the CDP1802 machines
share are in [`src/cores/shared`](../shared/README.md) and `src/devices`.

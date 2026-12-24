# Pecom

Ei Niš's Pecom 32 and Pecom 64. What it does, how it was checked and what is open is in
[`docs/pecom.md`](../../../docs/pecom.md).

| File | Contents |
|---|---|
| `pecom.h/.cpp` | The machine: memory, ports, keyboard, media, settings and the factory |
| `tests/` | `[pecom]`; they need the firmware |

The wiring follows MAME's driver (BSD-3-Clause, Miodrag Milanovic). No code was taken from it. The video and sound chip
is in `src/devices/video/cdp1869`, and what the CDP1802 machines share in [`src/cores/shared`](../shared/README.md).

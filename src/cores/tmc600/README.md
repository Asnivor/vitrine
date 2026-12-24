# Telmac TMC-600

Telercas's TMC-600. What it does, how it was checked and what is open is in
[`docs/tmc600.md`](../../../docs/tmc600.md).

| File | Contents |
|---|---|
| `tmc600.h/.cpp` | The machine: memory, ports, keyboard, media, settings and the factory |
| `tests/` | `[tmc600]`; they need the firmware |

The wiring follows MAME's driver (BSD-3-Clause, Curt Coder). No code was taken from it. The video and sound chip is in
`src/devices/video/cdp1869`, and what the CDP1802 machines share in [`src/cores/shared`](../shared/README.md).

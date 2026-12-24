# COMX-35

Comx World Operations' COMX-35 of 1983, with its expansion box. What it does, how it was checked and what is open is in
[`docs/comx35.md`](../../../docs/comx35.md).

| File | Contents |
|---|---|
| `comx35.h/.cpp` | The machine: memory, ports, keyboard, media, settings and the factory |
| `disk_card.h/.cpp` | The floppy card with its drives and disks |
| `tests/` | `[comx35]`; they need the firmware |

The wiring follows MAME's driver and cards (BSD-3-Clause, Curt Coder). No code was taken from them. The video and sound
chip is in `src/devices/video/cdp1869`, the keyboard encoder in `src/devices/io/cdp1871`, and what the CDP1802 machines
share in [`src/cores/shared`](../shared/README.md).

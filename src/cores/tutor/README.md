# Tomy Tutor

The Tutor, the Pyuuta and the Pyuuta Jr. What the core does, how it was checked and what is open is in
[`docs/tutor.md`](../../../docs/tutor.md).

| File | Contents |
|---|---|
| `tutor.h/.cpp` | The machine: memory, ports, tape, settings and the factory |
| `keyboard.h/.cpp` | The keys and controllers, or the Jr's buttons |
| `tms9995_debug.h` | The debugger's services over the TMS9995 |
| `tests/` | `[tutor]`; they need the firmware |

The memory map, ports and keys are from MAME's `tutor.cpp` (GPL-2.0-or-later,
`licenses/MAME-tutor-GPL-2.0-or-later.txt`). The processor is
[`cpu/tms9900`](../../devices/cpu/tms9900/README.md)'s TMS9995.

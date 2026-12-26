<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SWTPC 6800

Southwest Technical Products' 6800 Computer System (1975). How it works, what runs and what is open:
[`docs/swtpc.md`](../../../docs/swtpc.md).

| File | What it is |
|---|---|
| `swtpc.cpp` | The whole machine: memory, the port cards' places, the serial card with its terminal, the disk card, and the core's factory |

The processor is `devices/cpu/m6801` as a 6800. The terminal is `cores/shared/h19_console.h`, its line
`cores/altair/acia_port`, the disks `cores/shared/flux_station.h` with `formats/flex_dsk`.

## Where it comes from

Written for Vitrine from what SWTBUG and FLEX do when they are run. From MAME's `src/mame/swtpc/swtpc.cpp` and
`src/devices/bus/ss50/dc5.cpp` (BSD-3-Clause, 68bit) come the cards' places in the memory and the disk card's register.

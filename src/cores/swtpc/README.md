<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SWTPC 6800 and 6809

Southwest Technical Products' 6800 Computer System (1975) and its 6809 successor. How it works, what runs and what is open:
[`docs/swtpc.md`](../../../docs/swtpc.md).

| File | What it is |
|---|---|
| `swtpc.cpp` | The 6800: memory, the port cards' places, the serial card with its terminal, and the core's factory |
| `mp09.cpp` | The 6809: its board with the address translation, the serial card and terminal |
| `disk_card.cpp` | The disk card of both: a DC-3, or the 6809's DC-4 with double density |

The processors are `devices/cpu/m6801` as a 6800 and `devices/cpu/m6809`. The terminal is `cores/shared/h19_console.h`, its line
`cores/altair/acia_port`, the disks `cores/shared/flux_station.h` with `formats/flex_dsk`.

## Where it comes from

Written for Vitrine from what SWTBUG, S-BUG and FLEX do when they are run, and from the DC-4's schematic. From MAME's
`src/mame/swtpc/swtpc.cpp`, `swtpc09.cpp`, `swtpc09_m.cpp` and `src/devices/bus/ss50/dc5.cpp` (BSD-3-Clause, 68bit) come
the cards' places in the memory, the address translation and the disk card's register.

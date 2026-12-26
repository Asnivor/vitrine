<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DEC Rainbow 100

Digital's Rainbow 100, 100-B and 190 (1982). How it works, what runs and what is open:
[`docs/rainbow.md`](../../../docs/rainbow.md).

| File | What it is |
|---|---|
| `rainbow.cpp` | The machine: both processors and their mailboxes, the ports, the floppy and hard disks, the serial ports with the mouse, the settings' memory, and the core's factory |
| `video.cpp` | The VT100's picture of DC011 and DC012: rows that name the next, attributes, smooth scrolling |
| `graphics.cpp` | The colour graphics option round a uPD7220 |
| `keyboard.cpp` | The LK201's keys by their codes, and the on-screen keyboard |

The 8088 is `cores/shared/i8086_unit.h`, the Z80 `devices/cpu/z80`, the keyboard `devices/io/lk201`, the serial chips
`devices/io/i8251` and `devices/io/z80dart` (as a uPD7201), the disk chips `wd1793` and `wd1002` (as a WD1010), the
mouse `cores/ibmpc/serial_mouse`.

## Where it comes from

Written for Vitrine from Digital's manuals and from what the ROMs and Digital's diagnostics do when they are run. From
MAME's `src/mame/dec/rainbow.cpp` (GPL-2.0-or-later) come the ROMs' places and the interrupts' order, from `vtvideo.cpp`
(BSD-3-Clause) the attributes' brightness, the underline's row and the stretched dot; both by Miodrag Milanovic and
Karl-Ludwig Deisenhofer.

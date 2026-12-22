<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple IIGS

The Apple IIGS with ROM 00, 01 or 03. See [`docs/apple2gs.md`](../../../docs/apple2gs.md) for the machine, its timing,
the media, the firmware, the software tried and what is left out.

| File | What it holds |
|---|---|
| `apple2gs.cpp/.h` | The core: settings, controls, media queues, services, factory. |
| `machine.cpp/.h` | The FPI and the Mega II: the memory map, the two speeds, the softswitches, interrupts, the clock, the paddles, the speaker. |
| `timing.h` | The 14.318 MHz clock and the 65 cycles of a line. |
| `video.cpp/.h` | The Mega II's text and graphics modes and the VGC's Super Hi-Res. |
| `key_glu.cpp/.h` | The keyboard GLU with its microcontroller and the desktop bus. |
| `sound_glu.cpp/.h` | The sound GLU with the Ensoniq 5503 and its 64 KB. |
| `disk_port.cpp/.h` | What hangs on the IWM: 3.5-inch drives, 5.25-inch drives, hard disks. |
| `smartport.cpp/.h` | Hard disks as devices on the SmartPort bus. |
| `block_disk.cpp/.h` | A hard disk's image. |
| `keyboard.cpp/.h` | The keyboard's keys, their codes, the on-screen layout and the bindings. |
| `firmware.cpp/.h` | The ROMs. |
| `tests/` | Tests, some with synthetic ROMs and some with local firmware and disks. |

## Where it comes from

`machine`, `timing`, `video`, `key_glu` and `sound_glu` are ported from MAME's `apple2gs.cpp`, `apple2gs_cpu.cpp` and
`apple2video.cpp` (BSD-3-Clause, R. Belmont), with the structure changed: the processor drives the machine, and the rest
catches up. The keyboard's codes are from MAME's `a9m0330.cpp`. The disk port, the SmartPort bus, the hard disks and the
core are Vitrine's own.

The core uses the 65C816, the M50740 microcontroller, the desktop bus devices, the clock, the Z8530, the ES5503, the IWM,
Apple's drives and disk formats, and the band-limited synth in `src/devices/`.

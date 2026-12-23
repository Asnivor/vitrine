<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# UKNC

The Elektronika MS 0511, the Soviet school computer with two PDP-11s on chips. What it does, how it was checked and what
is open is in [`docs/uknc.md`](../../../docs/uknc.md).

| File | Contents |
|---|---|
| `uknc.h/.cpp` | The machine: both processors' memory maps and registers, power, sound, media, settings and the factory |
| `channels.h` | The five channels between the processors, and the vectored interrupts of each |
| `timer.h` | The programmable timer, which is also the speaker's oscillator and measures the tape |
| `display.h/.cpp` | The list of lines that the picture is drawn from, its palettes and its cursor |
| `keyboard.h/.cpp` | The keys, their codes and how they are scanned |
| `tests/` | `[uknc]`; most need the firmware |

The processors are `src/devices/cpu/k1801vm2/`, the disk controller `src/devices/storage/floppy/controllers/k1801vp128/`
with the drives of `src/cores/shared/vp128_station.h`.

The memory maps, the registers, the channels, the timer, the keyboard and the display list are derived from UKNCBTL
(github.com/nzeemin/ukncbtl, LGPL-3.0-or-later, `licenses/LGPL-3.0.txt`).

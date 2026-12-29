<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HP 150

`hp150.cpp` is the machine, `keyboard.cpp` the keys, the touch screen and the processor that scans them, and `video.cpp` the
picture. Derived from MAME's `hp150` driver (Pascal Gervaix), with what it leaves out from HP's Technical Reference Manual.
The drives are the shared `devices/storage/drives/hp_amigo`, and the bus chip `devices/io/tms9914`.
[`docs/hp150.md`](../../../docs/hp150.md) has the hardware and what is open.

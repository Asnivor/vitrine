<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Elektor TV Games Computer

`tvgc.cpp` is the machine. What it does, how it was checked and what is open is in [`docs/tvgc.md`](../../../docs/tvgc.md).

The processor is `src/devices/cpu/s2650/`, the picture `src/devices/video/s2636/`, the extension's sound `src/devices/sound/ay3891x/`, and the
sticks are the VC 4000's (`src/cores/vc4000/sticks.h`). `tests/` has `[tvgc]`; the real monitor and programs are local.

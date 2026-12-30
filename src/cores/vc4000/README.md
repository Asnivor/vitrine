<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Interton VC 4000 and its relatives

`vc4000.cpp` is the console, `effects.h` the sounds behind its effects register, `sticks.h` the sticks and `program.h` the `.tvc` files, which `tvgc` has too. What it does, how it was checked and what is open is in
[`docs/vc4000.md`](../../../docs/vc4000.md).

The processor is `src/devices/cpu/s2650/`, the picture, tone and inputs `src/devices/video/s2636/`. `tests/` has `[vc4000]`, partly with
real cartridges, which are local.

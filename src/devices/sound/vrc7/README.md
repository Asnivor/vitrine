<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Konami VRC7, the sound

`Vrc7`: the FM voices in Konami's cartridge chip of 1991, which only Lagrange Point uses. The chip is a cut-down YM2413 with six voices and
instruments of its own, and Aaron Giles' ymfm (BSD-3-Clause, by vcpkg) has it as `ds1001`; this is the wrapper with Vitrine's timing, as `ym2413` is.
The chip's banks and its interrupt counter are in `src/cores/nes`. `tests/` has `[vrc7]`.

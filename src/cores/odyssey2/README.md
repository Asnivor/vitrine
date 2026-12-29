<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Magnavox Odyssey 2, Philips Videopac and Videopac+

`odyssey2.cpp` is the console, with the mixing of its two pictures; `cartridge.*` the kinds of cartridge; `controls.*` the keyboards and
sticks; `computer.*` the two modules with a processor of their own. What it does, how it was checked and what is open is in
[`docs/odyssey2.md`](../../../docs/odyssey2.md).

The processor is `src/devices/cpu/mcs48/`, the picture and sound `src/devices/video/i8244/`, the Videopac+'s second picture
`src/devices/video/ef9340/`, The Voice's chip `src/devices/sound/sp0256/`. `tests/` has `[odyssey2]`, partly with real cartridges, which are
local.

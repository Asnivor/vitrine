<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ColecoVision

`coleco.cpp` is the console with the Super Game Module, `controls.{h,cpp}` what is plugged into its two sockets. What it does,
how it was checked and what is open is in [`docs/coleco.md`](../../../docs/coleco.md).

The hand controllers and what turns (`coleco_pad.h`) and the cartridge boards (`coleco_cartridge.{h,cpp}`) are in
`src/cores/shared/`: the Bit 90 has both, the ADAM the controllers. `tests/` has `[coleco]`, partly with real cartridges, which are
local.

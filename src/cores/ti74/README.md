<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TI-74 and TI-95

The `ti74` core, in `ti74.cpp`: both models on the shared TMS7000, with the TMS70C46's own registers (port E for the
keys, the dock bus) answered by the machine, the HD44780 drawn as each model's glass shows it, and a cartridge slot.
After MAME's `ti74.cpp`. See `docs/ti74.md`.

The core exposes PC, SP, ST, A and B to the debugger and traces TMS7000 instructions.

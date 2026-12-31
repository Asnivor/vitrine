<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TI CC-40

The `cc40` core, in `cc40.cpp`: the shared TMS7000 as a TMS70C20, the gate array's registers (RAM chip sizes, ROM and
cartridge pages, the clock's divider, the power latch), the HD44780 shown as one line of 31 with its indicators, a
`MatrixKeyboard` on ports A and B, a cartridge slot, and battery-backed SaveRam for the 6K or 18K machine RAM. After
MAME's `cc40.cpp`. See `docs/cc40.md`.

The core exposes PC, SP, ST, A and B to the debugger and traces TMS7000 instructions.

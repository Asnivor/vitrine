<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp PC-1500

The `pc1500` core, in `pc1500.cpp`: the LH5801 with the LH5810 port chip, the clock chip, the sounder on port C, the
display's memory drawn as 156 by 7 dots with its indicator words, the keys, RAM by the module chosen, and the
CE-150's ROM, port chip and cassette recorder (not its plotter).
After MAME's `pc1500.cpp`. See `docs/pc1500.md`.

The core exposes P, S, X, Y, U, A and T to the debugger and traces LH5801 instructions.

`.bas` and `.txt` files are typed as BASIC listings through the machine's own keys.

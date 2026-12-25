<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MOS 6530 and 6532

The ports and interval timer of the 6530 (RRIOT: 1K of ROM, 64 bytes of RAM; two in every KIM-1) and the 6532 (RIOT: 128
bytes of RAM; the SYM-1 and AIM-65). The RAM and ROM are ordinary memory, so the machine keeps them in its map and only
the I/O addresses come here.

Written for Vitrine from the MOS MCS6530 and MCS6532 datasheets. What a read does to the timer after it has passed zero
(the flag goes and the divider counts again) follows Stella's measurements of the 6532, as behaviour; MAME's `mos6530.cpp`
(BSD-3-Clause) was read beside the datasheets. No code was taken.

| Address | Read | Write |
|---|---|---|
| 0, 2 | port A, port B | their latches |
| 1, 3 | the direction registers | the same |
| 4 (+8: with the interrupt) | the timer | 6530: the timer, divided by 1, 8, 64 or 1024 (A0, A1). 6532: the edge detector |
| 5 | the flags: bit 7 the timer's, bit 6 PA7's | as 4 |
| 14h-17h | | 6532: the timer |

`tick()` runs one cycle. `set_port_a()` and `set_port_b()` are what the machine drives the pins with, `port_a()` and
`port_b()` what the chip does. The 6530's interrupt leaves by PB7 where a board joins them; `irq()` is the same signal.

Tests: `tests/mos6530_tests.cpp` (`[mos6530]`).

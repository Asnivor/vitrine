<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 80186 and 80188

`I80186<Link>` and `I80188<Link>`, instances of [X86Core](../x86/core/README.md). Only the CPU: the timers, DMA channels, interrupt
controller and chip selects that share its chip belong to a machine that has one.

Vitrine's own, not ported. There is no suite of recorded tests for this processor. `tests/i80186_tests.cpp` checks what sets it
apart from its neighbours: PUSH SP, flags 12 to 15, words that wrap in a segment, the return address of a division error, and
the instructions it added. The 80286's suite covers the shared code.

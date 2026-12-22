<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Zilog Z8530 SCC (Apple IIGS)

Two serial channels in asynchronous mode: transmit buffer and shifter, a three-character receive FIFO, the baud-rate
generators from PCLK or RTxC, local loopback and echo, and the receive, transmit and external/status interrupts with
RR2's and RR3's reports. The class knows nothing of the machine: it is given its clocks and its time.

**Written from** Zilog's SCC/ESCC user manual; no code was ported.

**Left out:** the synchronous modes (so AppleTalk), the DPLL, break, parity checking, the zero-count interrupt and the
interrupt-acknowledge daisy chain, which the Apple IIGS doesn't connect.

**To be joined at merge** with the Z8530 the Macintosh branch is writing: this folder's name marks it as the Apple
IIGS's until then.

**Tests:** `tests/z8530gs_tests.cpp`.

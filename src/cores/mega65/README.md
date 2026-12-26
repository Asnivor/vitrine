<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MEGA65

The core for the MEGA65. `machine.*` is the board: memory in 28 bits, the four I/O personalities, the DMA controller,
the arithmetic unit, the keyboard's queue and what the hypervisor does. `mega65.cpp` is the core that the host sees:
settings, firmware, media, the debugger's services.

Everything about it, its sources and their licences, is in [docs/mega65.md](../../../docs/mega65.md).

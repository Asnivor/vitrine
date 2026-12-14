<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8257 DMA controller

The 8257 programmable DMA controller of the Radio-86RK family (`src/cores/radio86rk`): four
channels, the mode/status register, rotating priority, auto-load and terminal count, with the
reverse read/write mode some machines (the Radio-86RK) wire to move memory to the CRT controller.

## Where it comes from

Ported from MAME's `src/devices/machine/i8257.cpp` and `i8257.h` (BSD-3-Clause, Curt Coder and Carl;
the register decode, the S0-S4 transfer state machine, the channel modes, priority and auto-load).
The licence and origin are recorded in `licenses/MAME-radio86-BSD-3-Clause.txt` and
`THIRD-PARTY-NOTICES.md`.

Changed from MAME: a Vitrine device with `I8257Host` for the bus, memory and I/O callbacks, clocked
by the machine through `clock()` (one CPU cycle per call) while `active()`; no MAME scheduler or
execute interface.

## The model

- **Registers** are decoded as MAME's memory-mapped form: offset bit 3 clear selects a channel's
  address (even) or count/mode (odd) register, offset 8 is the mode/status register; the shared
  high/low byte toggle advances on every access.
- **Reverse read/write** (`set_reverse_rw_mode`): a transfer mode written as 01 becomes the
  8257's memory-to-I/O read (what the 8275 needs), and reads back as written.
- **Transfer states** follow MAME's `execute_run`: SI picks a channel, S0 raises HRQ and waits for
  the CPU's HLDA input (`set_hlda`), S1-S4 read memory or I/O and write the other side, pulse TC
  at the last byte, advance the address and 14-bit count, and either continue on the next channel
  or drop HRQ.
- **Host interface**: `dma_memory_read/write`, `dma_io_read/write`, `dma_verify`, `dma_hrq`,
  `dma_tc`, `dma_dack`.

## Tests

`tests/i8257_tests.cpp`: registers and reverse mode; a channel 2 memory-to-I/O transfer with
HRQ/HLDA and terminal count; a write transfer; the state round-trip.

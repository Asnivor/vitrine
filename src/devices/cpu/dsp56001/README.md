<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DSP56001

Motorola's 24-bit digital signal processor, as the Atari Falcon030 has it: 32 MHz, half an instruction a clock, with
32K words of zero-wait memory outside the chip.

| File | What |
|---|---|
| `dsp56001.h`, `dsp56001.cpp` | The processor, its interrupts, the host port and the SSI |
| `dsp56001_rom.cpp` | The logarithm and sine tables in the data ROMs |
| `dsp56001_disassembler.cpp` | One instruction as text |

## Where it comes from

The behaviour, the clocks and the ROM tables come from Hatari's `src/falcon/dsp_cpu.c`, `dsp_core.c` and `dsp_core.h`
(ARAnyM and Hatari developers, GPL-2.0-or-later). The code is written afresh:

- the accumulators are 64-bit integers, and one decoder replaces Hatari's table of a function for each operation;
- a program that waits on the spot for the host or the serial port is skipped forward to the end of the time slice;
- ROR sets N from the result, as the manual says, where Hatari sets it from the bit shifted out;
- WAIT and STOP sleep, SWI interrupts, and an undefined instruction takes the illegal instruction interrupt.

The disassembler is written from Motorola's user's manual.

## Not emulated

- The SCI and its timer: the Falcon connects nothing to them.
- The IRQA and IRQB pins, and wait states set in the bus control register.
- DO loops that end too close to another change of flow, which the manual forbids.

## Tests

`tests/dsp56001_tests.cpp`, tag `[dsp56001]`: arithmetic, rounding, limiting, division, loops, the address modes and
their delay, the memory map, the host port, interrupts, the serial port, the state, and the disassembler.

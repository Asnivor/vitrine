<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 6805

Two processors of one family live here. They were written side by side and are to become one.

## `m6805.h`: `M6805<Bus, Kind>`

The processor in Motorola's 6805 microcontrollers, for whichever of them has it: `M6805<Bus, Kind>`. `Hmos6805` is the
first family's (`cpu/m68705p3/`), `Hc05` the later one's (`cpu/m68hc05/`), which adds MUL, STOP and WAIT, is quicker and
has more address lines and a longer stack.

- Every instruction with its flags, and the cycles of each family from Motorola's books (*M6805 HMOS Family User's
  Manual*, *M68HC05 Applications Guide*). An instruction's time passes first and then it acts.
- The microcontroller gives it memory, time and the vector of the interrupt that is asked for.

**Origin:** written for Vitrine from those books, first as part of the 68HC05E1.

**Left out:** BIL and BIH see the interrupt pin high.

**Tests:** those of the two microcontrollers.

## The MC6805R2

| File | What |
|---|---|
| `m6805_processor.h` | `M6805Processor<Machine>`: the registers and instructions that the 6805 and the 68HC05 have in common. |
| `mc6805r2.h` | `Mc6805r2<Link>`: the MC6805R2 (Thomson's EF6805R2), with its ports, timer and converter |
| `m6805_disassembler.h/.cpp` | one instruction as text |

### Where it comes from

The instructions are written from Motorola's book. The R2's times for each opcode, its memory map and what its timer does come from MAME's
`src/devices/cpu/m6805/m6805.cpp`, `m68705.cpp` and `m68705.h` (BSD-3-Clause; Aaron Giles, Vas Crabb).

### The model

- **Time** is in cycles, four of the clock's. An instruction acts first, and then its time passes for the timer and the converter; the board counts it.
- **Interrupts**: the INT pin by its falling edge, which is remembered, and the timer as long as its flag stands, in this order.
- **The timer** counts down once in 128 cycles, as the known parts' masks have it.
- **The converter** takes 30 cycles from the choice of a voltage, and then goes on by itself. Its four channels above the inputs are the references.

### Left out

- The second interrupt pin and its register at 0Ah.
- The timer's own pin, which is taken as high.
- The self-check ROM is there only if the ROM file has it.

`tests/` has `[m6805]`.

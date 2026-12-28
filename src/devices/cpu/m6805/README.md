<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 6805

The processor in Motorola's 6805 microcontrollers, for whichever of them has it: `M6805<Bus, Kind>`. `Hmos6805` is the
first family's (`cpu/m68705p3/`), `Hc05` the later one's (`cpu/m68hc05/`), which adds MUL, STOP and WAIT, is quicker and
has more address lines and a longer stack.

- Every instruction with its flags, and the cycles of each family from Motorola's books (*M6805 HMOS Family User's
  Manual*, *M68HC05 Applications Guide*). An instruction's time passes first and then it acts.
- The microcontroller gives it memory, time and the vector of the interrupt that is asked for.

**Origin:** written for Vitrine from those books, first as part of the 68HC05E1.

**Left out:** BIL and BIH see the interrupt pin high.

**Tests:** those of the two microcontrollers.

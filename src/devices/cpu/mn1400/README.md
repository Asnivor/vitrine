<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MN1400 and MN1405

Matsushita's 4-bit microcontrollers of 1977: `Mn1400<Link>`. Lakeside's Computer Perfection and Tomy's Basketball run on one.

## Origin

Ported from MAME's `src/devices/cpu/mn1400/` (BSD-3-Clause, hap; `licenses/MAME-handhelds-BSD-3-Clause.txt`).

- `mn1400.h`: the CPU, header-only over the machine's wiring (no virtual calls). `step()` runs one instruction and
  returns its cycles, of three clocks each.
- `Mn1400Model`: 1 KB of program and 64 digits of memory, or twice of both.
- `Mn1400Pins`: which pads of C and D have a pin. `kMn1400SmallPackage` is the package with 28.
- `set_outputs()` takes the array in front of D, a Berkeley PLA text (`src/devices/logic/pla/`).
- `mn1400_disassembler.h`: the mnemonics. A branch on several flags names them all: `BNCZ` goes when neither is set.

Not here, as in MAME: the pin that the counter counts (CSLCT and SNS1). The counter can be written and read.

## Tests

`tests/mn1400_tests.cpp`: arithmetic and its flags, the memory, branches in a page, calls, the outputs with the array and
the small package.

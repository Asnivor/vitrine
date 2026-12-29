<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MM5799

National Semiconductor's 4-bit microcontroller of 1977 (also marked MM4799), the first of the COPS and the ancestor of the
COP400: `Mm5799<Link>`. Mattel's Basketball, Soccer and Hockey run on it, and Sinclair's Cambridge Programmable.

## Origin

Ported from MAME's `src/devices/cpu/cops1/` (BSD-3-Clause, hap; `licenses/MAME-handhelds-BSD-3-Clause.txt`).

- `mm5799.h`: the CPU, header-only over the machine's wiring (no virtual calls). `step()` runs one instruction and
  returns its cycles, of four clocks each.
- `Mm5799Options`: what National set in a customer's chip: how the 96 digits of memory lie, and which digit `LB 10`
  means. Options that no known chip uses aren't here: K and INB low when active, `AXO` that reads SI at once, and `EXC+`
  that doesn't skip on digit 13.
- The program has 1.5 KB at $000 to $1FF and $400 to $7FF. A page of 64 is counted through with a shift register
  (`mm5799_next_place`).
- `set_figures()` takes the output array, a Berkeley PLA text (`src/devices/logic/pla/`).
- `mm5799_disassembler.h`: the data book's mnemonics.

Different from MAME: SO isn't passed on, since nothing here is wired to it.

## Tests

`tests/mm5799_tests.cpp`: the order of a page, arithmetic and its skips, the memory's two layouts, calls into the last pages,
the flags, the figures and the blanking after a digit.

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Logic arrays in Berkeley's format

`BerkeleyPla` reads the text form in which the arrays inside single-chip processors are published (the instruction and output
arrays of a TMS1000, read from photographs of the die) and answers what the array gives for its inputs. Vitrine's own, after the
format's description in UC Berkeley's *espresso(5)* manual page. Only true outputs are handled (`1` drives, `0` and `~` don't).

Used by `cpu/tms1000`. Tests: `tests/berkeley_pla_tests.cpp` (`[pla]`).

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 80386 and 80486

`I80386Sx<Link>`, `I80386Dx<Link>` and `I80486<Link>`, instances of [X86Core](../x86/core/README.md): 32-bit registers and addresses,
paging, virtual 8086 mode, debug registers; and the 80486's instructions, WP bit and alignment check.

Vitrine's own, not ported, but for the signed division's steps (see X86Core).

Tests:
- `tests/i80386_sst_tests.cpp`: SingleStepTests' recordings of a real 80386EX in real mode.
- `tests/test386_tests.cpp`: test386.asm (GPL-3.0-or-later), which goes through protected mode, paging, faults, rings, virtual
  8086 mode and task switches. docs/x86.md says how to assemble it.
- `tests/i80386_tests.cpp`: debug registers and the 80486's own.
- `../x86/tests/protected_mode_tests.cpp`: the 80286's protection.

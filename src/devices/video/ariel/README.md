<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Ariel

Apple's palette and digital-to-analogue converter of the Macintosh LC and LC II: 256 colours of 24 bits, an address
register that moves on after each three bytes, a control register and a key colour. What the pixels are is the machine's
business (the V8's, `cores/mac/`).

**Ported from** MAME's `src/mame/apple/ariel.cpp` (BSD-3-Clause, R. Belmont and Patrick Mackinlay).

**Left out:** the control and key colour registers are kept and do nothing.

**Tests:** `tests/ariel_tests.cpp`.

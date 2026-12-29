<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Sharp SM5A, SM510, SM511 and SM512

The four-bit processors for watches and pocket games with a liquid crystal display: Nintendo's Game & Watch, and the games of Tiger,
Konami, Elektronika and Tronica. `Sm510<Link>` is a class template over the chip's pins, an instruction at a time. It has the
divider, the sound (from the divider, or the melody of the later two) and the display's registers, which are read and not sent out.

- `sm510.h`: the processor, derived from MAME's `src/devices/cpu/sm510/` (BSD-3-Clause, hap; see `THIRD-PARTY-NOTICES.md`).
- `sm510_disassembler.*`: Sharp's mnemonics. Vitrine's own.

Not here: the SM500, SM530 and SM590, which are other chips of the family. What the later two's opcodes 60 36 and 60 37 do, the
speed of the instructions, was worked out from the games; Sharp's name for them isn't known.

Tests: `tests/sm510_tests.cpp` (`[sm510]`). The games of `src/cores/lcdgames` run it too.

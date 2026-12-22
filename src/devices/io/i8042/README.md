<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8042: the PC AT's keyboard controller

`I8042` does what IBM's program in the 8042 does: ports 60h and 64h, the command byte, the translation of scan codes, the A20
gate, the CPU's reset, and on a PS/2 the mouse's port. `AtKeyboard` is the keyboard at the other end of the cable.

- **Behavioural.** The microcontroller isn't emulated, so no ROM is needed. Its delays are round figures: 20 microseconds to
  take a command or give an answer, 900 for a byte to or from the keyboard, 5 milliseconds for the self-test.
- `advance(microseconds)` moves both on. The machine reads the pins: `keyboard_interrupt()`, `mouse_interrupt()`, `a20()`
  and `take_reset()`.
- **Keys** are numbered by their code in scan code set 2, with E000h added for the ones that send E0h first.
- **The keyboard** has the 84-key AT's and the enhanced one's behaviour: the 16-byte buffer, typematic, the shifts that the
  enhanced keyboard puts round its extra keys, Print Screen and Pause.

Written for Vitrine from IBM's PC AT and PS/2 Technical References; nothing is ported.

Not modelled: scan code set 3 (the command is acknowledged and the set stays), passwords, the diagnostic dump (ACh), parity
and time-out errors on the cable.

Tests: `tests/i8042_tests.cpp` (`[i8042]`), and the AT's BIOS on the bench machine (`cpu/x86/tests/at_post_tests.cpp`).

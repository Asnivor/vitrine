# Heath H19

Heath's video terminal of 1979 (Zenith's Z-19), also the terminal half of the H88, H89 and Z-89: a Z80 at 2.048 MHz with
Heath's 4K program, a 6845, 2K of display memory, an INS8250 and a keyboard with an encoder. `H19Terminal` runs the
program itself, so its escape codes (Heath's and ANSI's), its graphics characters, its 25th line and its switches all work as
that program makes them.

- `run_to()` takes clocks of the 12.288 MHz crystal, which are the picture's dots.
- `picture()` is 640 by 250 dots; `speaker()` the bell and the key click.
- The keys are named by their places in the keyboard ROM. The encoder (an MM5740) isn't modelled: a pressed key is sent
  once, and again and again with REPEAT held.
- Three ROMs are needed: program (444-46), characters (444-29) and keyboard (444-37).

Written for Vitrine. The memory, the ports and the sounds' lengths are described by MAME's `src/devices/bus/heathzenith/tlb/`
(BSD-3-Clause, Mark Garlanger), used as a description. The keys' places come from the keyboard
ROM's own contents, and the special keys' from the program's tables. The repeat rate, 40 a second, is MAME's and unchecked.

Tests: `tests/h19_tests.cpp`, tag `[h19]`, with a small program of our own; the core's tests run Heath's.

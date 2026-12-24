<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ASCII terminal

A video terminal of 24 lines of 80 characters for computers without a screen of their own. It is our own work and not a
copy of one maker's circuit: it acts on the characters it is sent, and draws them in a font of our own.

- `ascii_terminal.h`, `ascii_terminal.cpp`: `AsciiTerminal`, the screen, the codes and a queue of 32 characters for the
  computer; `TerminalBell`, the tone of BEL (800 Hz for a fifth of a second, chosen by us).
- Types: the ADM-3A (`ESC =` row column, and control characters), TeleVideo's 912 and 920 (the same with clearing,
  inserting, deleting, dim and reverse), and the VT52 with what Heath's H19 and others added (`ESC E`, `L`, `M`, `N`,
  `p`, `q`).
- Left out: block mode, protected fields, the graphics characters, the status line and the terminal's own set-up.
- Tests: `tests/ascii_terminal_tests.cpp`, tag `[terminal]`.

How a machine uses it:

1. Each character that leaves the serial chip goes to `receive()`. The machine keeps the time: a character arrives when
   its last bit has.
2. The keyboard calls `send()` and `send_arrow()`. `cores/shared/terminal_keyboard.h` has a keyboard for this.
3. When the serial line is free, `take()` gives the next character for the serial chip.
4. Once a frame, `draw()` paints 640 by 240 dots. Pass `cursor_shown` off for part of the time and the cursor blinks.
5. After `take_bell()` says that the bell rang, call `TerminalBell::ring()`; call `run_to()` before the sound of a frame
   is taken.
6. Both have `sync_state()`.

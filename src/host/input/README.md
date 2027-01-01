<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Input

From the computer's keys, pads and mouse to the controls of a machine. The frontend gives names of keys and buttons;
nothing here knows about SDL.

| File | What it is |
|---|---|
| `binding.*` | what is held down, by name, and what a control is bound to |
| `default_bindings.*` | the bindings that a machine starts with |
| `analogue.*` | sticks, and pairs of keys in their place |
| `input_chain.*` | bindings, then overrides by scripts, then a playing movie, which outranks the others, as in BizHawk |

Tests: `input_tests.cpp` and `default_bindings_tests.cpp` in `tests/unit/host`.

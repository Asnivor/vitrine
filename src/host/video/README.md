<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Picture

What is decided about a picture without drawing it.

| File | What it is |
|---|---|
| `beam.*` | how much of a tube's light each refresh of the display shows ([docs/crt-motion.md](../../../docs/crt-motion.md)) |
| `film_look.*` | how a recording is filmed again: size, screen, case ([docs/re-shoot.md](../../../docs/re-shoot.md)) |
| `picture_crop.*` | how far the empty borders of a picture can be cropped |

Tests: `beam_tests.cpp`, `film_look_tests.cpp` and `picture_crop_tests.cpp` in `tests/unit/host`.

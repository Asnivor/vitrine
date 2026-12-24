<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Transam Triton

| File | What it is |
|---|---|
| `triton.*` | The machine: memory map, ports, panel, picture and models |
| `tape_port.*` | The cassette's UART and its modem of tones |
| `keyboard.*` | The keys and their rows |

- Origin: Vitrine's own, with the connections from MAME's driver (Nigel Barnes, BSD-3-Clause).
- Not there: the disk system.
- Tests: `tests/triton_tests.cpp` (`[triton]`). Document: `docs/triton.md`.

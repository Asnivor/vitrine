<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Powertran Cortex

| File | What it is |
|---|---|
| `cortex.*` | The machine: memory map, the serial I/O bus and the services |
| `disk_unit.*` | The TMS9909 with its drives and their slots |
| `tape_modem.*` | The cassette's two tones |
| `keyboard.*` | The keys and their rows |

- Origin: Vitrine's own, from the circuits in *Electronics Today International* (1982 to 1983) and the ROM's source, with
  the keyboard's contacts from MAME's driver (Robbbert, BSD-3-Clause).
- Not there: the V9938 and TMS2797 boards, the memory mapper.
- Tests: `tests/cortex_tests.cpp` (`[cortex]`). Document: `docs/cortex.md`.

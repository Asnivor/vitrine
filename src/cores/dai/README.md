<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# DAI Personal Computer

| File | What it is |
|---|---|
| `dai.*` | The machine: memory map, waits, ports and models |
| `video.*` | The picture's list in RAM and its modes |
| `sound.*` | Three voices and the noise, mixed in stereo |
| `keyboard.*` | The keys and their rows |

- Origin: Vitrine's own, from the machine's reference manual and circuit diagrams (1980) and MAME's driver (Krzysztof
  Strzecha and Nathan Woods, BSD-3-Clause).
- Not there: the AM9511 mathematics chip, disks, cards on the outside bus.
- Tests: `tests/dai_tests.cpp` (`[dai]`). Document: `docs/dai.md`.

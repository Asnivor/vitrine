<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Rewind

The states that rewinding goes back through.

| File | What it is |
|---|---|
| `rewinder.*` | states in a ring of bytes, the oldest dropped first. How often one is taken adapts to the room there is. The design is BizHawk's |

Tests: `savestate_tests.cpp` in `tests/unit/host`.

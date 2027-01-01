<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Test ROMs

Runs our own test ROMs (`tests/roms`), which stand in for a machine's firmware so that a core can be tested anywhere.

| File | What it is |
|---|---|
| `test_rom.*` | reads a test.json, runs its ROM and compares what comes out |

See [`docs/ci.md`](../../../docs/ci.md), "Tests without firmware".

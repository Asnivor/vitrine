<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Debugging

The tools behind the debug windows, for any core. They work without a window, so scripts and tests have them too.

| File | What it is |
|---|---|
| `debugger.*` | breakpoints, watchpoints, and stepping into, over and out |
| `ram_search.*` | finds where a game keeps a value, by narrowing down (BizHawk's RAM Search) |
| `ram_watch.*` | watched values and how they are shown (BizHawk's RAM Watch) |

Tests: `debugger_tests.cpp` in `tests/unit/host`.

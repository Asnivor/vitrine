<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 68000 family (Moira)

The Motorola 68000, and the 68010 to 68040 for later machines, as **Moira** by Dirk W. Hoffmann
(github.com/dirkwhoffmann/Moira, commit 990e3d5, MIT: `licenses/Moira-MIT.txt`). Moira is cycle-exact on the 68000
and 68010 (with `MOIRA_PRECISE_TIMING`), and is verified against MAME's microcoded 68000, Musashi, WinUAE's
cycle-exact core and the SingleStepTests suite. It is the CPU of vAmiga, the source of Vitrine's Amiga core.

## Origin

- `moira/`: Moira's `Moira/` folder, **vendored unmodified**; each file has three lines prepended (its SPDX
  identifier, `Derived from:` with the commit, and a note). Do not edit these files: take a newer Moira by copying it
  in again.
- `moira_hooks.h`: Vitrine's own. The default definitions of Moira's optional hooks (see below).

## How a machine uses it

Moira's interface to the machine (`read8`, `read16`, `read32`, `write8`..., `sync`, the interrupt vector, the
exception and instruction delegates) is declared in `moira/MoiraInterface.h`. Vitrine builds Moira with
`MOIRA_VIRTUAL_API false`, so those are **plain member functions bound at link time, with no virtual call per bus
access**. The price is that each machine needs its own copy of Moira in its own namespace:

1. In CMake, `vitrine_add_moira(<library> <namespace> [MOIRA_* definitions])` (`src/devices/CMakeLists.txt`) builds a
   copy with `MOIRA_NAMESPACE=<namespace>`. Link it `PRIVATE` to the machine's library: its definitions must reach
   only the files that include `Moira.h`, and `Moira.h` stays out of the machine's public headers.
2. In one `.cpp`, inside `namespace <namespace> { ... }`, define `Moira::read8` to `Moira::write32`, define any
   optional hook the machine needs (most need `sync`, which runs the rest of the machine up to the CPU's next bus
   access, and `readIrqVector`) with its `VITRINE_MOIRA_HOST_<NAME>` macro set, then `#include "moira_hooks.h"` for
   the rest.
3. Derive the machine's CPU class from `Moira` (the hooks reach the machine by `static_cast` from `this`).

Moira's `MOIRA_COMPATIBILITY` mode chooses whose behaviour to copy where real chips are undocumented: the machines
use the default (the hardware's, as Moira's author measured it); the test runner uses MAME's.

## Tests

- `tests/m68000_sst_tests.cpp` (`[m68000]`, local data): the **SingleStepTests** 68000 suite
  (github.com/SingleStepTests/m68000, MIT; 127 files, 317,500 recorded instructions; local in
  `tests/data/local/m68000/sst/v1/`), run on a copy of Moira in MAME compatibility mode (`vitrine_moira_sst`), since
  the suite was recorded from MAME's 68000. Every instruction's registers, memory, cycle count and every bus access
  (cycle, direction, size, address, data, function code) are compared. The default test runs the first 100 of each
  file; `[.m68000-full]` runs them all. The runner's file reader and comparison are ported from Moira's
  `Tests/Common/SSTFile.cpp` and `Tests/Smoke/Smoke.cpp` (MIT).

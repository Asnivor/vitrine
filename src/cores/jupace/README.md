<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Jupiter Ace

The Jupiter Ace core covers the 3K, 16K and 32K RAM models, including the Deep Thought disk interface and
SP0256 speech option. See [`docs/jupace.md`](../../../docs/jupace.md) for models, hardware, firmware, settings,
media, tests and open items.

## Where it comes from

MAME supplies the `.ace` snapshot decode and `.tap` waveform format: its Jupiter Ace and tape-format rows are
BSD-3-Clause in `THIRD-PARTY-NOTICES.md`. Deep Thought, the core wrapper and the remaining top-level files name
no upstream origin and are Vitrine's own.

| File | What it holds |
|---|---|
| `jupace.cpp/.h` | Core factory, RAM models, Z80 machine state, ports and services. |
| `deep_thought.cpp/.h`, `dti.h` | Deep Thought disk-interface registers, media and ACIA/control wiring (`devices/storage/floppy/formats/dti` reads the images). |
| `devices/storage/snapshot/ace` | MAME-derived `.ace` snapshot reader and register patching. |
| `jupace_tape.cpp/.h` | MAME-derived `.tap` tape blocks and sampled waveform. |
| `keyboard.cpp/.h` | Jupiter keyboard matrix and on-screen controls. |
| `tests/` | Catch2 boot, tape/disk, speech and determinism tests. |

The core uses Z80, the one-bit beeper and synth, SP0256, tape deck/formats, MC6821/MC6850 and the CRT monitor
from `src/devices/`.

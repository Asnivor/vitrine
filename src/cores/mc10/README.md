<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TRS-80 MC-10 and Alice

The MC-10 core covers the Tandy/TRS-80 MC-10, Matra Alice, Alice 32 and Alice 90. See
[`docs/mc10.md`](../../../docs/mc10.md) for machines, settings, firmware, media, tests and open items.

## Where it comes from

MAME supplies the MC-10/Alice machine maps, keyboard matrices and CoCo CAS tape format. M6801 CPU and format
portions are BSD-3-Clause, and the source headers and `THIRD-PARTY-NOTICES.md` preserve the upstream
copyrights and Vitrine modifications.

| File | What it holds |
|---|---|
| `mc10.cpp/.h` | Core factory, model selection, controllers and media/services. |
| `machine.cpp/.h` | MC6801/bus/memory model and Alice/MC-10 machine wiring. |
| `keyboard.cpp/.h` | MAME-derived keyboard matrices and key legends. |
| `model.h` | Supported model identifiers and descriptions. |
| `tape.cpp/.h` | MAME-derived CoCo CAS tape block and waveform handling. |
| `tests/` | Catch2 boot, tape, EF9345 video and determinism tests. |

The core uses M6801/M6801 disassembly, EF9345 and MC6847 video, tape deck/formats, serial printer and the band-limited synth
from `src/devices/`.

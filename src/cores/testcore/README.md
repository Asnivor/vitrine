<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Test core

`testcore` is the permanent synthetic host fixture, not a real machine. It exercises the core contract, frame
loop, settings, input, memory domains, savestates, rewind, audio/video and deterministic execution. See
`CLAUDE.md` and [`docs/implementation-plan.md`](../../../docs/implementation-plan.md) for the fixture and host
requirements.

## Where it comes from

The test core is Vitrine's own GPL-3.0-or-later source. It has no third-party origin in its headers or in
`THIRD-PARTY-NOTICES.md`.

| File | What it holds |
|---|---|
| `testcore.cpp/.h` | Synthetic framebuffer/audio core, sync/cosmetic settings, input, media, memory and savestate state. |

The test core uses Vitrine's `emu` contract and host media interfaces directly. It does not use shared devices
from `src/devices/`.

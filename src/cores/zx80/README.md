<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sinclair ZX80

The ZX80 core covers the Sinclair ZX80 and its cassette media. See
[`docs/zx80.md`](../../../docs/zx80.md) for hardware, settings, media, tests and open items.

## Where it comes from

The top-level ZX80 files name no upstream origin and are Vitrine's own GPL-3.0-or-later source.

| File | What it holds |
|---|---|
| `zx80.cpp/.h` | Core factory, ZX80 frame/memory/I/O state, ULA-style video and services. |
| `keyboard.cpp/.h` | ZX80 keyboard matrix and on-screen keyboard controls. |
| `zx_tape.cpp/.h` | ZX tape-block reader/writer and waveform handling. |
| `tests/` | Catch2 ZX80 boot, tape and determinism tests. |

The core uses Z80 and Z80 tracing, the tape deck and tape-format devices from `src/devices/`.

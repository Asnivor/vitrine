<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sinclair ZX81

The ZX81 core covers the Sinclair ZX81 and its tape/disk attachments. See
[`docs/zx81.md`](../../../docs/zx81.md) for models, memory, settings, media, firmware, tests and open items.

## Where it comes from

The top-level ZX81 files name no upstream origin and are Vitrine's own GPL-3.0-or-later source.

| File | What it holds |
|---|---|
| `zx81.cpp/.h` | Core factory, ZX81 frame/memory/I/O state, video and media/services. |
| `zx81_disk.cpp/.h` | ZX81 disk-interface and disk image handling. |
| `zx81_tape.h` | ZX81 tape-block declarations. |
| `tests/` | Catch2 ZX81 boot, tape/disk and determinism tests. |

The core uses Z80 and Z80 tracing, the tape deck and tape-format devices from `src/devices/`.

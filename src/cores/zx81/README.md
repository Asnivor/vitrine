<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sinclair ZX81

The ZX81 core covers the Sinclair ZX81, the Timex Sinclair 1000 and 1500, the Lambda 8300, the Brazilian TK85 and Ringo R-470, and their tape/disk
attachments. See
[`docs/zx81.md`](../../../docs/zx81.md) for models, memory, settings, media, firmware, tests and open items.

## Where it comes from

The top-level ZX81 files name no upstream origin and are Vitrine's own GPL-3.0-or-later source.

| File | What it holds |
|---|---|
| `zx81.cpp/.h` | Core factory, ZX81 frame/memory/I/O state, video and media/services. |
| `keyboard.cpp/.h` | The keyboards as they look, with their printing, and the Ringo's own keys. |
| `lambda8300.cpp/.h` | The Lambda 8300's keyboard, tape routine addresses and colour palette. |
| `zx81_graphics.cpp/.h` | The boards that change the picture: characters in RAM, the QS Character Board, the Chroma 81, and the files of colours and characters. |
| `zx81_disk.cpp/.h` | The Larken disk interface and an inserted disk (`devices/storage/floppy/formats/larken` reads the images). |
| `zx81_tape.h` | ZX81 tape-block declarations. |
| `tests/` | Catch2 ZX81 boot, tape/disk and determinism tests. |

The core uses Z80 and Z80 tracing, the AY-3-8912, the ZX Printer, the tape deck and tape-format devices from `src/devices/`.

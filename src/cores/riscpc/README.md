<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Risc PC and A7000

Acorn's 32-bit machines: the Risc PC 600 and 700, the A7000 and the A7000+, with RISC OS 3.5 to 4.39. See
[`docs/riscpc.md`](../../../docs/riscpc.md) for the machines, settings, media, firmware, tests and open items.

Vitrine's own source, written from the chips' data sheets and Acorn's technical reference manuals; no code is ported.

| File | What it holds |
|---|---|
| `riscpc.cpp/.h` | The model table, the `Core` with its services, settings, firmware and factory |
| `board.cpp/.h` | The motherboard: the memory map, the processor's bus and the order in which things happen |
| `iomd.cpp/.h` | IOMD, and the same part of the ARM7500: interrupts, timers, DMA, the PS/2 ports, I2C's lines, memory timing |
| `vidc20.cpp/.h` | VIDC20: the clocks, the picture's timing, palette, pointer and 16-bit sound |
| `super_io.cpp/.h` | The combined I/O chip's floppy, IDE and configuration registers |
| `storage.cpp/.h` | The floppy, hard disk and CD-ROM slots |
| `keyboard.cpp/.h` | The controls, their PS/2 codes and the on-screen keyboard |
| `time.h` | The one clock that everything is counted in |

Shared parts: `devices/cpu/arm` (`arm32`), `devices/io/ps2_mouse`, `devices/io/i8042` (the AT keyboard),
`devices/storage/ide`, `devices/storage/floppy`, and from the Archimedes core its clock chip and floppy drive.

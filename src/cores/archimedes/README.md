<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Acorn Archimedes

The Archimedes core covers the A300 and A400 series, the BBC A3000, the A540, the A5000 and the ARM250 machines (A3010,
A3020, A4000) with Arthur or RISC OS. See [`docs/archimedes.md`](../../../docs/archimedes.md) for the machines,
settings, media, firmware, tests and open items.

## Where it comes from

Vitrine's own GPL-3.0-or-later source, written from VLSI's 1990 *Acorn RISC Machine Family Data Manual* (MEMC, VIDC,
IOC), Acorn's A3000 and 500/R200 technical reference manuals and MAME's `aa310.cpp` and `upc82c710.cpp` as behavioural
references; no code is ported, so the files carry no `Derived from:` line. The disc formats ported from MAME live in
`devices/storage/floppy/formats/acorn/` with their own notice.

| File | What it holds |
|---|---|
| `archimedes.cpp/.h` | The motherboard: the model table, the bus (MEMC, IOC, the Super I/O ports, IOEB), clocking (8 MHz, the ARM3's cache clock, the ARM250's 12 MHz memory), the `Core`, settings, firmware and factory. |
| `memc.cpp/.h` | MEMC1a: the page table and protection, DRAM row timing, ROM waits, video, cursor and sound DMA. |
| `ioc.cpp/.h` | IOC: interrupts, the four timers, KART, the control register's I2C and the IF input. |
| `vidc.cpp/.h` | VIDC1a: display timing, pixels, palette, cursor and the eight sound channels. |
| `cmos.cpp/.h` | The PCF8583 CMOS RAM and clock on I2C. |
| `keyboard.cpp/.h` | The keyboard and mouse at protocol level, the controls and the on-screen keyboard. |
| `floppy.cpp/.h` | The drive with the WD1772 and its latches, or the 82C710/711's uPD765 with DMA; media slots. |
| `storage.cpp/.h` | The slots: the floppy, and the hard disk on the HD63463 or on IDE. The Risc PC uses it too, with its CD-ROM. |
| `firmware.inc` | The ROM and CMOS dumps by OS and byte (or 16-bit) lane. |
| `tests/` | Catch2 chip tests and local-firmware machine tests. |

Shared devices used: `devices/cpu/arm` (the ARM2, ARM3 and ARM250), `devices/storage/floppy` (the WD1772, the uPD765,
the drive, ADF/JFD/APD, SCP and IPF), `devices/storage/hard_disk/hd63463` and `devices/storage/ide`.

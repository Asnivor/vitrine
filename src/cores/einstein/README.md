<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Einstein

The Tatung Einstein TC-01 (core id `einstein`): a Z80A at 4 MHz, 64K of RAM with the Xtal MOS ROM switched out by
port &24, a TMS9929A (PAL) with 16K of VRAM, an AY-3-8910 whose ports scan the keyboard, a Z80 CTC, a Z80 PIO, an
8251 USART, an ADC0844 for two analogue joysticks and a WD1770 with one or two 3" drives. MOS 1.2 and 1.21 are a
sync setting. The Einstein 256 is its second model: a V9938 with 192K, a 16K MOS 2.1 and switched joysticks. The design, hardware, firmware, controls, settings, media, tests and open items are in
[`docs/einstein.md`](../../../docs/einstein.md).

The new shared device is the Z80 PIO in `src/devices/io/z80pio` (ported from MAME, BSD-3-Clause).

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Taos

Apple's video chip of the Bandai Pippin: a megabyte of memory of its own, shown in 256 colours or in 32,768 (whose three
parts each go through the palette), and registers for the timing of a monitor or a television. It also reads the switch at
the back that says which of the two is connected.

`Taos` holds the registers and draws the whole picture from the memory as it is at that moment. The machine says when the
picture ends and begins, by `timing()` and its pixel clock.

**Ported from** DingusPPC's `devices/video/taos.cpp` (GPL-3.0-or-later): which register is what.

**Left out:** the hardware's convolution of lines for televisions, and a picture that changes while it is drawn.

**Tests:** `tests/taos_tests.cpp`.

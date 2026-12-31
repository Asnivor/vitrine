<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Geneve 9640

Myarc's Geneve 9640 of 1987: a whole computer on a card for the TI-99/4A's expansion box.

| File | What it is |
|---|---|
| `geneve.*` | the card: the TMS9995, the video chip, the clock, the keyboard's and the box's connections |
| `gate_array.*` | the gate array: the memory mapper, the GROM simulator, the keyboard's register and the wait states |
| `disks.h` | the disk card's drives as slots |

It is built from these parts of `src/devices/`: [`cpu/tms9900`](../../devices/cpu/tms9900),
[`io/tms9901`](../../devices/io/tms9901), [`rtc/mm58274`](../../devices/rtc/mm58274),
[`sound/sn76489`](../../devices/sound/sn76489),
[`storage/floppy/formats/flux`](../../devices/storage/floppy/formats/flux), [`video/v9938`](../../devices/video/v9938).

It shares code with these cores: [`ibmpc`](../../cores/ibmpc), [`ti99`](../../cores/ti99), [`tutor`](../../cores/tutor).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/geneve.md`](../../../docs/geneve.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/geneve`](../../../tests/roms/geneve).

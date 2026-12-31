<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sinclair QL

Sinclair's QL of 1984, and CST's Thor, which was built on it.

| File | What it is |
|---|---|
| `ql.*` | the computer: the 68008, the memory map, the models |
| `zx8301.*` | the picture chip |
| `zx8302.*` | the peripheral chip: interrupts, clock, Microdrives, serial ports |
| `ipc.*` | the second processor, an 8049 for keys, sound and serial data |
| `keyboard.*` | the key matrix and the national keyboards |
| `keyboard_line.*` | the Thor's keyboard socket |
| `media.*` | the slots: Microdrive cartridges, ROM cartridge, disks |
| `trump_card.*` | Miracle's Trump Card: memory and disk drives |
| `thor.*` | the board that makes a Thor 8 of a QL |

It is built from these parts of `src/devices/`: [`cpu/mcs48`](../../devices/cpu/mcs48),
[`io/i8042`](../../devices/io/i8042), [`io/mc6821`](../../devices/io/mc6821), [`io/mc6850`](../../devices/io/mc6850),
[`printer/serial_printer`](../../devices/printer/serial_printer), [`rtc/mc146818`](../../devices/rtc/mc146818),
[`sound/beeper`](../../devices/sound/beeper), [`sound/synth`](../../devices/sound/synth),
[`storage/ata`](../../devices/storage/ata),
[`storage/floppy/controllers/wd1772`](../../devices/storage/floppy/controllers/wd1772),
[`storage/floppy/formats`](../../devices/storage/floppy/formats),
[`storage/floppy/formats/flux`](../../devices/storage/floppy/formats/flux),
[`storage/microdrive`](../../devices/storage/microdrive),
[`storage/scsi/bus_disk`](../../devices/storage/scsi/bus_disk).

It shares code with these cores: [`ibmpc`](../../cores/ibmpc).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/ql.md`](../../../docs/ql.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/ql`](../../../tests/roms/ql).

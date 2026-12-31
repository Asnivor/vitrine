<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# IBM PC and compatibles

IBM's PC, XT, PCjr and AT, and compatibles from Amstrad, Olivetti, Tandy, Thomson and the Soviet Union, up to 486
machines.

| File | What it is |
|---|---|
| `ibmpc.*` | the core: models, settings, slots, for the PC and its closest relatives |
| `at_machine.*` | the same for the PC AT and its successors, with an 80286, 80386 or 80486 |
| `board.*` | the PC's system board and slots, with the ports of the Tandy and the PCjr |
| `at_board.*` | the AT's system board and cards |
| `tandy286_board.*` | the Tandy 1000 TX and TL: an 80286 on a Tandy 1000 |
| `amstrad_system.*` | the Amstrad PC1512's and PC1640's own ports |
| `amstrad_video.*` | the PC1512's picture |
| `iga.*` | the PC1640's graphics adapter |
| `m24_system.*` | the Olivetti M24's own ports, keyboard and mouse |
| `m24_video.*` | the M24's picture |
| `cga.*` | the Colour Graphics Adapter |
| `mda.*` | the monochrome adapter and the Hercules card |
| `jr_video.*` | the PCjr's and the Tandy 1000's picture |
| `color_monitor.*` | the 15.7 kHz colour display and how it follows the sync pulses |
| `composite.*` | the colours that a composite monitor makes of the CGA's dots |
| `cassette.*` | the cassette recorder |
| `disks.*` | the diskette adapter and drives, the hard disks |
| `firmware.*` | which ROMs a model and its cards need |
| `game_port.*` | the joystick adapter |
| `keyboard.*` | the PC's keyboard at its serial line |
| `keyboard_layouts.*` | the keys of every keyboard |
| `at_keys.*` | the AT keyboards' keys as controls |
| `jr_keyboard_line.*` | the PCjr's infrared keyboard signal |
| `parallel_port.*` | the printer port |
| `serial_port.*` | a serial port and what is plugged in |
| `serial_mouse.*` | a Microsoft serial mouse |
| `sound_cards.*` | AdLib, Sound Blaster, a printer port converter, MPU-401, UltraSound |
| `time.h` | the master clock, in which every crystal is a whole number |

It is built from these parts of `src/devices/`: [`cpu/i80286`](../../devices/cpu/i80286),
[`cpu/i80386`](../../devices/cpu/i80386), [`cpu/i8086`](../../devices/cpu/i8086),
[`cpu/mcs48`](../../devices/cpu/mcs48), [`cpu/tms7000`](../../devices/cpu/tms7000), [`cpu/x86`](../../devices/cpu/x86),
[`cpu/x87`](../../devices/cpu/x87), [`io/i8042`](../../devices/io/i8042), [`io/i8237`](../../devices/io/i8237),
[`io/i8253`](../../devices/io/i8253), [`io/i8259`](../../devices/io/i8259), [`io/ins8250`](../../devices/io/ins8250),
[`io/mpu401`](../../devices/io/mpu401), [`io/ppi8255`](../../devices/io/ppi8255),
[`io/ps2_mouse`](../../devices/io/ps2_mouse), [`nvram/nmc93c46`](../../devices/nvram/nmc93c46),
[`rtc/mc146818`](../../devices/rtc/mc146818), [`rtc/mm58174`](../../devices/rtc/mm58174),
[`sound/gf1`](../../devices/sound/gf1), [`sound/pssj`](../../devices/sound/pssj),
[`sound/saa1099`](../../devices/sound/saa1099), [`sound/sn76489`](../../devices/sound/sn76489),
[`sound/sound_blaster`](../../devices/sound/sound_blaster), [`sound/synth`](../../devices/sound/synth),
[`sound/ymopl`](../../devices/sound/ymopl), [`storage/cartridge/ibm_pcjr`](../../devices/storage/cartridge/ibm_pcjr),
[`storage/floppy/analysis`](../../devices/storage/floppy/analysis),
[`storage/floppy/controllers/upd765`](../../devices/storage/floppy/controllers/upd765),
[`storage/floppy/formats/flux`](../../devices/storage/floppy/formats/flux),
[`storage/floppy/formats/pc`](../../devices/storage/floppy/formats/pc),
[`storage/hard_disk`](../../devices/storage/hard_disk),
[`storage/hard_disk/at_fixed_disk`](../../devices/storage/hard_disk/at_fixed_disk),
[`storage/hard_disk/xt_fixed_disk`](../../devices/storage/hard_disk/xt_fixed_disk),
[`storage/optical/atapi_drive`](../../devices/storage/optical/atapi_drive),
[`storage/optical/cd_image`](../../devices/storage/optical/cd_image),
[`storage/tape/deck`](../../devices/storage/tape/deck), [`storage/tape/formats`](../../devices/storage/tape/formats),
[`video/crtc6845`](../../devices/video/crtc6845), [`video/ega_vga`](../../devices/video/ega_vga).

Parts follow MAME (`db241df3f0`), MartyPC (`05c0d08`). The head of each file says what was taken and under which
licence.

What is emulated, how it was checked and what is open is in [`docs/ibmpc.md`](../../../docs/ibmpc.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/ibmpc`](../../../tests/roms/ibmpc).

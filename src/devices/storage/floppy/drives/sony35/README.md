<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Sony 3.5" drives

Apple's three drives with Sony mechanisms, on the IWM's drive interface.

| Model | Drive | Heads | Speed |
|---|---|---|---|
| `k400K` | OA-D34V | 1 | set by the computer (`set_speed`) |
| `k800K` | MP-F51W | 2 | its own, by cylinder: 394, 429, 472, 525, 590 rpm |
| `kSuperDrive` | MP-F75W | 2 | the same for GCR; in its MFM mode 300 rpm, or 600 for a 720K disk |

The computer reads and sets sixteen one-bit registers: three phase lines and the head select line (SEL) address
them, the fourth phase line (LSTRB) writes. They give the disk's presence, its write protection, track 0, the
tachometer (60 pulses a revolution), the disk-changed latch, readiness and the drive's kind, and set the step, its
direction, the motor and the eject.

The angle is an integer: a fraction of a revolution in 44 bits. A speed change starts a new line from the angle
reached, so nothing drifts and every platform agrees. A flux change sits in the middle of its cell. More than three
clear cells in a row give the noise a real head amplifier makes, by a hash of the place and the revolution: weak
bits differ each time round, but the same run always gives the same noise.

## Origin

MAME `src/devices/imagedev/floppy.cpp`, `mac_floppy_device` and the two drives (Nathan Woods, Olivier Galibert,
Miodrag Milanovic, BSD-3-Clause): the registers and the speeds.

## Not modelled

- The time a step takes (it is immediate; the drive never reports itself busy stepping).
- The head's settling, and the motor's changing speed as it starts: the drive reports "not ready" for two revolutions.

## Tests

`tests/sony35_tests.cpp`, tag `[sony35]`.

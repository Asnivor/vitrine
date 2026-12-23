<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# IWM

Apple's Integrated Woz Machine (343-0041): the disk controller of the Macintosh, the Apple IIc and the IIGS. It is a
clean class: the machine gives it its clock's count and the drive on each enable line (`IwmDrive`), and it knows
nothing else about either. The Macintosh's and the Apple IIGS's were joined into this one on 2026-12-22: the Macintosh's
times count its clock, the IIGS's half of it.

- **Sixteen addresses, eight lines.** An access sets or clears one of PH0-PH3, the motor, the drive select, Q6 and
  Q7; Q6 and Q7 then pick the data, status, handshake or mode register.
- **Reading.** The flux changes come from the drive with their times. A window of 14 or 16 clocks (28 or 32 in slow
  mode) around each decides whether a cell is set, and re-centres on every change, so a track a tenth too fast or
  slow still reads. A byte is ready when its top bit is set. In asynchronous mode it is held until it is read, and
  cleared 14 clocks later.
- **Writing.** A cell every two windows from the byte in the buffer; the handshake register's bit 7 asks for the next
  and bit 6 falls if it came too late, which closes the write gate.
- **The bus's clock.** On an Apple II, Q3 times what is written in synchronous mode. It isn't steady there, so the
  machine counts it (`IwmBusClock`); without one, FCLK does.
- **The motor's timer.** With mode bit 2 clear, the drive stays enabled for 2^23 clocks after it is let go.

It runs lazily: an access, or `sync()`, brings it up to the time given. A machine calls `sync()` before it changes
anything the drive answers with (speed, head, disk).

## Origin

MAME `src/devices/machine/iwm.cpp` and `iwm.h` (Olivier Galibert, BSD-3-Clause), rewritten to take flux and give
cells one at a time through an interface, with no allocation.

## Not modelled

- The test bit of the mode register (bit 5) and the reserved bits' effects.

## Tests

`tests/iwm_tests.cpp`, tag `[iwm]`: registers, lines, timer, framing at three speeds, a write and its underrun, a
state in the middle of a byte. `tests/iwm_disk_tests.cpp`: real tracks of both sizes read, and written with the handshake
and by the bus's clock, with the drives of `drives/apple`.

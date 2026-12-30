<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# YMZ263B

Yamaha's MMA: two channels of samples, which play or record through queues of 128 bytes, three timers and a MIDI port. The AdLib Gold card has one, and
Yamaha's [Copera](../../../../docs/pico.md).

- `step()` is one tick of 1.89 microseconds (529,200 a second). A sample at 44.1 kHz takes twelve.
- `select()` is the register's number, `write()` and `read()` a channel's data port, `read_status()` the status, which takes back what it reports.
- Samples are 8 or 12 bits, or Yamaha's ADPCM in 4 bits. The volume is linear.
- `receive()` and `take_sent()` are the MIDI port. A byte takes 169 ticks to go out. The interrupt that asks for more ends when the
  status is read, though its bit stays: the Copera's programs send nothing then when they have nothing.

## Origin

The registers, formats and times are 86Box's (@ be2200c23e, `src/sound/snd_ymz263b.c` and `snd_adlibgold.c`, GPL-2.0-or-later), which follow the AdLib
Gold's developer's manual. The class is written anew, and the masks and resets of register 0Dh follow what the Copera's programs do with them.

## Not here

The game port, a DMA controller's side of the queues, and interleaving both channels through one port.

## Tests

`tests/ymz263_tests.cpp`: a queue that empties and reports, the ADPCM there and back, the timers, MIDI both ways.

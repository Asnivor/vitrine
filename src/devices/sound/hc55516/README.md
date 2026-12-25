<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HC-55516 (delta modulation codec)

Harris's CVSD codec, which makes sound from one bit a clock. The Victor 9000 (Sirius 1) plays its beeps and speech
through one.

## Origin

Ported from MAME's `src/devices/sound/hc55516.cpp` by Aaron Giles and Jonathan Gevaryahu, with thanks to Zonn Moore
(BSD-3-Clause; `licenses/MAME-hc55516-BSD-3-Clause.txt`): the digital filters bit for bit, as they are on the chip.

Not modelled: the encoder (recording), the /FZ and AGC pins. The filters after the chip are the machine's.

## Tests

`tests/hc55516_tests.cpp`: which way the output goes, that the step grows and shrinks, that silence settles.

# uPD7002

The NEC uPD7002 four-channel A/D converter: the BBC Micro's analogue port (two joysticks of two pots
each, fire buttons on the system VIA's PB4 and PB5), and the Master's.

## Origin

b2 by Tom Seddon (github.com/tom-seddon/b2), `src/beeb/src/adc.cpp`, GPL-3.0:
- 8-bit conversions take 4 ms and 10-bit ones 10 ms;
- the result is left-justified (the 10 bits in the top of the 16);
- the status register's MSB bits carry the top two bits of the last result;
- EOC goes low when a conversion ends and goes high again when the high byte is read.

## Use

- **Registers:** write register 0 to start a conversion; read 0 for the status, 1 and 2 for the
  result.
- **Clock:** `tick()` once a microsecond, which returns EOC (the BBC wires it to the system VIA's CB1).
- **Inputs:** the machine sets `channels` (0-1023) from the joysticks before each frame. Centred is 512.
  On a BBC joystick, left and up read high.

Not modelled: the VREF and analogue ground pins (a channel's level is simply its number).

Tests: `src/devices/io/upd7002/tests/upd7002_tests.cpp`.

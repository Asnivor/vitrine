# ADC0844

National Semiconductor's ADC0844: four analogue inputs through a multiplexer into an 8-bit successive-
approximation converter. Acorn's Plus 1 for the Electron has one for its analogue (joystick) port, at &FC70; its
end of conversion is bit 6 of the Plus 1's status register at &FC72.

- Writing the multiplexer address (MA0-MA3) starts a conversion; 40 us later the result is ready and INTR falls
  (`ready()`). Reading the result takes INTR high again.
- The addresses, as the data sheet's table has them: 0-3 (and 8-11) differential pairs, 4-7 single-ended CH1-CH4,
  12-14 pseudo-differential against CH4, 15 undefined (zero).
- The machine sets each input's level (`inputs`, 0-255).

## Where it comes from

Written from the data sheet's description; the multiplexer's table as MAME has it (`src/devices/machine/adc0844.cpp`
by Dirk Best, BSD-3-Clause).

## Tests

`tests/adc0844_tests.cpp`: the single-ended, differential and pseudo-differential addresses, the conversion's 40 us
and INTR, and a conversion restarted by a new address.

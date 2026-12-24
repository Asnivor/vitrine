# PSSJ

The converter of Tandy's PSSJ (part 8079021), the chip that has the parallel port, sound, serial port and joysticks of
the Tandy 1000 TL and SL and their successors.

## Origin

Vitrine's own, from the chip's specification in the *Tandy 1000 TL Technical Reference Manual* (its sections 6 and 7).

## In Vitrine

- **`PssjDac`** is what the chip has beside its SN76496 (which is `../sn76489`): a converter that a program writes to, that
  DMA feeds at 3.58 MHz over a 12-bit divider, or that plays one more sound channel of a pulse, ramp or triangle wave.
- **The level** follows the manual: seven volumes about 3 dB apart, the loudest like the sound chip's.
- **Recording** takes silence: nothing is plugged into the microphone socket.
- **Not modelled:** the bits that add an octave to the SN76496's tones and start all the dividers together (mode bits 5 and
  6), and the converter's part in reading the joysticks, which the machine has on its own.

`tests/pssj_dac_tests.cpp` checks the rate of the DMA requests, the interrupt, the waves and a saved state.

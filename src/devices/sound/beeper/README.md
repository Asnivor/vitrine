# Beeper

## Holds

- `one_bit_beeper.h`: `OneBitBeeper`, a one-bit speaker or tape EAR whose level changes add mono or stereo steps to a `StereoSynth`.

## Used by

The beeper is included by `src/cores/zxspectrum`, `amstradcpc`, `samcoupe`, `jupace`, and `jukebox`.

## Where it comes from

`one_bit_beeper.h` is ported from BizHawk's `src/BizHawk.Emulation.Cores/Sound/OneBitBeeper.cs`; its Vitrine modifications are GPL-3.0-or-later.

## Tests

There is no dedicated beeper test. The class is exercised by machine and tape tests that use one-bit speaker output.

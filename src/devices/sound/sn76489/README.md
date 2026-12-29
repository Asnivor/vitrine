# SN76489

The Texas Instruments SN76489 family's sound generator, as the BBC Micro's SN76489AN:
- three square-wave tones with 10-bit periods;
- a noise channel (white or periodic, at three fixed rates or tone 3's);
- a 4-bit attenuation per channel, in 2 dB steps.

## Origin

b2 by Tom Seddon (github.com/tom-seddon/b2), `src/beeb/src/SN76489.cpp`, GPL-3.0. b2's model is
measured on the BBC:
- a 15-bit LFSR, with white noise tapping bits 0 and 1;
- the seed reset by every write to the noise register;
- a period of 0 counting as 1024;
- the power-on state of full volume on the longest period (the BBC's beep).

## In Vitrine

- **The machine calls `tick()` at the chip's internal rate** (its clock / 16: 250 kHz on the BBC),
  with the write-enable line and the data bus. While the line is low the chip takes the byte on every
  tick, as b2 does.
- **Each change in the summed output is a band-limited step** into the machine's `StereoSynth`, the
  AY's standard. The 2 dB table is integers, so the output is the same on every platform.
- **Variants** (`set_variant`, as a VGM header gives them): the noise register's taps (`&0003` the
  SN76489AN's, the default; `&0009` Sega's), its length (15 or 16 bits), and whether a period of 0
  counts as 1024 or 1. The jukebox sets them from a VGM log's header. Not modelled: the
  NCR8496's inverted output; MAME's `sn76496.cpp` notes the differences.
- **`set_panning()`** is the Game Gear's register for its headphones, a bit for each channel on either side. The
  jukebox doesn't use it yet: VGM command &4F is passed over.
- **`write_byte()`** takes a byte at once, between ticks (a VGM log's write), and **`restore_bytes()`**
  gives the bytes that set every latch as it stands (a rip's start).

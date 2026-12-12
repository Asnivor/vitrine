# SCC

Konami's SCC (the 051649 "Sound Creative Chip"), the wavetable sound chip in Konami's MSX game cartridges
(Nemesis 2, Salamander, Space Manbow, F1 Spirit and others). It has five channels:
- each plays a 32-sample wavetable of signed bytes at clock / (32 x (period + 1));
- each has a 12-bit period and a 4-bit volume;
- channels 4 and 5 share one wavetable.

## Origin

Vitrine's own, written from the register map the MSX community documented:
- the MSX Assembly Page's SCC page;
- Sean Young's SCC notes.

The behaviour was not checked against openMSX's code: openMSX is GPL-2.0, and Vitrine does not port from it.
MSXHawk (BizHawk, MIT) has an SCC with the same register map but plays every channel per cycle, which is too
slow here. It was read, not ported.

## In Vitrine

- **The register window** is 256 bytes, which the cartridge mirrors over &9800-&9FFF:

  | Range | Contents |
  |---|---|
  | &00-&7F | The four wavetables (read and written) |
  | &80-&89 | The periods: low byte, then the high nibble |
  | &8A-&8E | The volumes |
  | &8F | The channel enables |
  | &90-&9F | A mirror of &80-&8F (write only) |
  | &E0-&FF | The test ("deformation") register: bit 5 makes a period write restart the channel's wavetable |

  Everything outside the wavetables reads &FF.
- **Timing:** the chip is clocked by the cartridge slot's 3.58 MHz, the MSX's CPU clock, so time is in CPU cycles.
- **Output is event driven:** the output steps only when a channel moves to its next sample. Each change in the
  sum goes into the machine's `StereoSynth` as a band-limited step, as the PSG's do.
- **Periods below 9** hold the channel where it is.
- **Not modelled:** the SCC-I (SCC+, in Konami's Sound Cartridge) with its fifth wavetable and its
  modes, and the rest of the test register.

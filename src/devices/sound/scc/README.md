# SCC

Konami's SCC (the 051649 "Sound Creative Chip") and SCC+ (the 052539), the wavetable sound chips in Konami's MSX
game cartridges (Nemesis 2, Salamander, Space Manbow, F1 Spirit and Snatcher's Sound Cartridge). It has five channels:
- each plays a 32-sample wavetable of signed bytes at clock / (32 x (period + 1));
- each has a 12-bit period and a 4-bit volume;
- plain SCC mode: channels 4 and 5 share one wavetable;
- SCC+ mode: channels 4 and 5 have separate wavetables.

## Origin

Vitrine's own, written from the register map the MSX community documented:
- the MSX Assembly Page's SCC page;
- Sean Young's SCC notes.

The SCC/SCC+ and its sound-cartridge view were additionally checked against MAME's BSD-3-Clause
`k051649.cpp` and `konami.cpp`:
- plain channel 4/&60-&7F waveform writes also write channel 5;
- SCC+ uses independent channel 4 and channel 5 wavetables.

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
- **SCC+ mode** moves the chip window to &B800-&BFFF. The five 32-sample wavetables occupy &00-&9F, periods occupy
  &A0-&A9, volumes &AA-&AE, the enable mask &AF, with &B0-&BF their mirror. The 052539's test register is at
  &C0-&DF in both of its modes (the 051649's at &E0-&FF): `set_k052539` says which chip it is. The
  cartridge's &BFFE/&BFFF mode register selects plain SCC or SCC+.
- **Timing:** the chip is clocked by the cartridge slot's 3.58 MHz, the MSX's CPU clock, so time is in CPU cycles.
- **Output is event driven:** the output steps only when a channel moves to its next sample. Each change in the
  sum goes into the machine's `StereoSynth` as a band-limited step, as the PSG's do.
- **Periods below 9** hold the channel where it is.
- **Origin:** the plain/SCC+ register and waveform behaviour is checked against MAME's BSD-3-Clause
  `k051649.cpp` (Bryan McPhail): plain SCC writes to channel 4's &60-&7F waveform also write channel 5,
  while MAME's `k052539` waveform map gives channels 4 and 5 separate wavetables. The
  `msx_cart_konami_sound_device` view in MAME's `konami.cpp` supplies the &9800 plain and &B800 SCC+ windows.

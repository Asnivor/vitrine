<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# AY-3-8910 / 8912 / 8913 and YM2149

General Instrument's programmable sound generator and Yamaha's version of it: three square-wave tone
channels, a noise generator, an envelope, the mixer and the volume DAC. The Spectrum 128 and its
successors, the Pentagon and other clones, the Amstrad CPC, the Dragon Professional, the TK85's sound generator, the Aquarius+ (two)
and the jukebox all use this one device (`ay3891x.{h,cpp}`); its tests are in `../tests/sound_tests.cpp`.
Its own public-interface unit tests are in `tests/ay3891x_tests.cpp`.

`Variant::AY_3_8914` is the Intellivision's: its registers are in another order (`ay8914_register()`), and a volume register has two bits
for the envelope, which make it a quarter, a half or the whole (BizHawk's `Consoles/Intellivision/PSG.cs`, MIT).

## Where it comes from

- **The chip's behaviour** is BizHawk's `Sound/AY391x.cs` (MIT, `licenses/BizHawk-MIT.txt`), itself based
  on Unreal Speccy's sndchip by SMT (public domain): the tone, noise and envelope counters, the 17-bit
  noise LFSR, the 16 envelope shapes and the mixer.
- **The AY's DAC** is Lion17's measurement, as Unreal Speccy and ZXTune (`src/devices/aym/src/volume_table.h`)
  both have it: 16 levels, each doubled to index the envelope's 32 steps.
- **The YM2149's DAC** is measured too: ayumi's `YM_dac_table` (Peter Sovietov, github.com/true-grue/ayumi,
  MIT, `licenses/ayumi-MIT.txt`), scaled to 16 bits. ZXTune's YM table agrees within 3% above the quietest
  levels. Its two lowest steps are silent and the quiet ones near it, which an even 1.5 dB a step (the
  table before 2026-10-29) got wrong.
- **The structure is Vitrine's own.** The chip steps at its base tick (the clock / 8, / 16 with the YM's
  /SEL low), and every change in the panned output goes to the machine's `StereoSynth` as a band-limited
  step at its moment, so nothing aliases.

## Checked against ayumi (2026-10-29)

ayumi models the chip as recorded from real AYs and YMs. Against it:

- **The same:** a tone period of 0 runs as 1; the envelope's 16 shapes, including which hold at the top
  or bottom; its 32 steps at the clock / (8 x period), the AY's 16 levels each held for two; a fixed
  volume *v* as level 2*v*+1; the mixer's tone and noise enables.
- **Fixed:** a noise period of 0 ran twice as fast as 1; it now runs as 1, as ayumi's does.
- **The YM's extras:** reading a register back gives what was written (the AY masks unused bits to 0), and
  /SEL halves the clock.

## Use

```cpp
devices::Ay3891x ay;
ay.set_variant(devices::Ay3891x::Variant::YM2149);
ay.init(1'773'400, 3'546'900, 70'908);  // chip clock, host clock, frame length in host cycles
ay.select_register(7);
ay.update(synth, t);  // the output up to host time t, with the old settings
ay.write(0x38);
ay.end_frame(synth);
```

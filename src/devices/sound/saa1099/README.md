# Philips SAA 1099

The SAM Coupé's sound chip. It has six tone generators, two noise generators, two envelope
generators and a stereo output. The chip itself is in `saa1099.{h,cpp}`; tests are in
`tests/saa1099_tests.cpp`.

## Where it comes from

- **The behaviour** is SAASound's (Dave Hooper, with Simon Owen; github.com/stripwax/SAASound,
  BSD-3-Clause, `licenses/SAASound-BSD-3-Clause.txt`). SAASound follows the real chip: Philips'
  notes, the DOSBox team's reverse engineering, Jepael's noise measurements, and recordings of real
  chips.
- **From SAASound:**
  - the envelope shapes;
  - the enveloped-level table (pulse density, measured: `EffectiveAmplitude`);
  - the LFSR polynomial;
  - the rules for buffered frequency and envelope data.
- **The structure is Vitrine's own.** SAASound ticks at the output rate with oversampling. This runs
  from edge to edge in the chip's clock:
  - a tone's half-period is exactly `(511 - offset) << (8 - octave)` clocks of 8 MHz;
  - a noise step is `256 << rate` clocks.

  Every change in the output goes to the machine's `StereoSynth` as a band-limited step at its exact
  moment, as the AY's do. Nothing aliases, and no filter is needed.
- **Also read as references:** MAME's `saa1099.cpp` (BSD-3-Clause, a simpler level model) and the
  MiSTer SAM core's `saa1099.sv` (GPL-2.0-or-later).

## Use

```cpp
saa.init(8'000'000, cpu_clock_hz, frame_length);  // chip clock, host clock, frame length (host)
saa.update(synth, t);                              // before each write, at host time t
saa.write_address(reg);                            // port &1FF on the SAM
saa.write_data(value);                             // port &FF
saa.end_frame(synth);
```

`set_channel_gain(channel, percent)` and `set_volume` change what is heard only, not the chip's state.

## Checked against SAASound

`tests/data/local/samcoupe/saa_compare/compare.cpp` (local, not built with Vitrine) builds SAASound
3.5 and drives both chips with the same register writes at the same 8 MHz times. Both outputs are
DC-blocked alike and aligned, then compared (2026-10-17):

| Case | Correlation (L, R) | Level vs. SAASound |
|---|---|---|
| Tones (three octaves, levels F/F, 8/3, F/0) | 0.994–1.000 | 0.996–1.009 |
| Noise at 15.6 kHz and 7.8 kHz; noise clocked by tone 0 | 0.990–0.993 | 1.015–1.017 |
| Noise at 31.25 kHz | 0.972 | 1.13 (see below) |
| Envelope, repeating decay, 4-bit (clocked by tone 1) | 0.994 | 1.001 |
| Envelope, triangle, 3-bit, right inverted | 0.993, 0.993 | 0.994 |
| Tone and noise mixed | 0.994 | 1.010 |
| Six-channel chord | 0.981 | 1.007 |
| Octave and offset changes (Philips' buffering) | 0.994 | 1.002 |

**The fastest noise:** most of its energy is above 22 kHz. Vitrine band-limits it; SAASound's
oversampled average lets part of it fold back. That is the 3% of correlation and the 13% of level,
and it doesn't count against Vitrine.

**The constant 23-sample offset** (0.5 ms) is the band-limited synth's kernel delay, as for the AY.

## Open

- **SAASound's own test disk** (`tests/SimCoupe dsk/testcases.dsk.gz`) is to be run once the SAM
  boots.
- **Unmodelled:** noise clocked at 8 MHz while sync is set (SAASound notes it, untested).

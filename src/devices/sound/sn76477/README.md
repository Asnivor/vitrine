<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Texas Instruments SN76477

The SN76477 complex sound generator ("Super Noise"): a one-shot, attack/decay envelope, a
super-low-frequency oscillator, a voltage-controlled oscillator, a noise generator and a noise
filter, selected and mixed by logic pins and programmed by external resistors and capacitors. The
Micronique Hector drives its 16 AU lines from memory-mapped latches (`src/cores/hector`).

## Where it comes from

Ported from MAME's `src/devices/sound/sn76477.cpp` and `sn76477.h` (Zsolt Vasvari's software,
Derrick Renaud's measurements and formulas; BSD-3-Clause, `licenses/MAME-sn76477-BSD-3-Clause.txt`).
The formulas, the chip constants, the LFSR and the per-sample capacitor update are MAME's; the
MAME device wrapper, logging, WAV writer and sound stream are replaced by a plain class whose level
changes are emitted into Vitrine's `StereoSynth`.

## The model

- The chip advances at a fixed internal sample rate (48 kHz, Vitrine's audio rate) through
  `generate()` or, in a machine, `run_to(host_time, frame_start, synth)`: each output sample is
  turned into a level step at the host time it falls on, scaled by `set_output_scale()`.
- The pin functions are MAME's: logic inputs (`enable_w`, `mixer_a/b/c_w`, `envelope_1/2_w`,
  `vco_w`, `noise_clock_w`), resistor pins in ohms, capacitor pins in farads or fixed voltages,
  and the two voltage pins (`vco_voltage_w`, `pitch_voltage_w`).
- `sync_state()` saves every pin value and internal capacitor/oscillator state, the RNG, the
  sample index and the emitted level, so a loaded state continues the same signal.

## Tests

`tests/sn76477_tests.cpp`: a VCO-only setup produces sound when enabled and silence when pin 9
inhibits it; a savestate round trip continues the same samples. The cross-platform determinism of
the double arithmetic follows Vitrine's other floating-point sound devices.

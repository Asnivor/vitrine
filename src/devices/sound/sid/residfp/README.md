# reSIDfp

This folder contains the ported libresidfp implementation behind Vitrine's SID wrapper. It is third-party code, not
Vitrine-owned source; the source files in this folder must not be edited.

## Holds

- `Dac.h`, `Dac.cpp`: MOS6581/MOS8580 DAC ladder models.
- `EnvelopeGenerator.h`, `EnvelopeGenerator.cpp`: SID ADSR envelope state and clocking.
- `ExternalFilter.h`, `ExternalFilter.cpp`: the SID external high-pass and low-pass filter.
- `Filter.h`, `Filter.cpp`: the common SID filter model and mixing interface.
- `Filter6581.h`, `Filter6581.cpp`: the MOS6581 filter implementation.
- `Filter8580.h`, `Filter8580.cpp`: the MOS8580 filter implementation.
- `FilterModelConfig.h`, `FilterModelConfig.cpp`: common filter-model configuration.
- `FilterModelConfig6581.h`, `FilterModelConfig6581.cpp`: measured MOS6581 op-amp curves and filter components.
- `FilterModelConfig8580.h`, `FilterModelConfig8580.cpp`: measured MOS8580 op-amp curves and filter components.
- `Integrator.h`: the integrator interface shared by the filter models.
- `Integrator6581.h`, `Integrator6581.cpp`: MOS6581 filter integrators.
- `Integrator8580.h`, `Integrator8580.cpp`: MOS8580 filter integrators.
- `Limiter.h`: output limiting.
- `Noise.h`: the SID noise generator state.
- `OpAmp.h`, `OpAmp.cpp`: op-amp transfer functions.
- `SID.h`, `SID.cpp`: the SID chip model, register access, voices, filter selection, clocks and resampling.
- `Spline.h`, `Spline.cpp`: spline-based filter and op-amp curves.
- `State.h`, `State.cpp`: libresidfp save/restore state representation.
- `state_sync.cpp`: Vitrine's field-by-field `StateArchive` savestate adapter.
- `Voice.h`: a SID voice's waveform and envelope state.
- `WaveformCalculator.h`, `WaveformCalculator.cpp`: combined waveform calculation tables.
- `WaveformGenerator.h`, `WaveformGenerator.cpp`: oscillator accumulator and waveform generation.
- `array.h`: the small fixed-array helper used by libresidfp.
- `residfp_defs.h`: chip and sampling definitions.
- `siddefs-fp.h`: generated SID fixed-point definitions.
- `resample/`: resampler implementations.
- `resample/PassThrough.h`: a pass-through resampler.
- `resample/Resampler.h`: the resampler interface.
- `resample/SincResampler.h`, `resample/SincResampler.cpp`: sinc resampling.
- `resample/TwoPassSincResampler.h`: the two-pass sinc resampler.
- `resample/ZeroOrderResampler.h`: zero-order hold resampling.

## Used by

The Vitrine SID wrapper in `src/devices/sound/sid/` uses this implementation. The c64, c128 and samcoupe cores include
that wrapper.

## Where it comes from

This is libresidfp by Dag Lem, Antti Lankila and Leandro Nini, ported from github.com/libsidplayfp/libresidfp at
commit `c179138`. Its source headers carry `GPL-2.0-or-later AND GPL-3.0-or-later` and the copyrights of
Leandro Nini, Antti Lankila and Dag Lem. `THIRD-PARTY-NOTICES.md` records it as libresidfp
(`src/devices/sound/sid/residfp/*`, with `state_sync.cpp` Vitrine-owned).

## Tests

`src/devices/sound/sid/tests/sid_tests.cpp` (`[sid]`, plus `[.sid-digest]`) exercises gated and idle voices, OSC3,
ENV3, the 6581 and 8580 filters, savestate continuation and sample digests through the Vitrine SID wrapper.

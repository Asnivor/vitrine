# Synth

## Holds

- `band_limited_synth.h`: `BandLimitedSynth`, `StereoSynth`, and their sample-rate, frame, mixer, and savestate interfaces.
- `band_limited_synth.cpp`: band-limited step integration, the windowed-sinc kernel, frame mixing, DC blocking, and state synchronisation.
- `band_limited_synth_kernel.inc`: the precomputed 32-phase, 48-tap synthesis kernel.

## Used by

The synth is used by the cores aquarius, apple2, atom, atari800, bbcmicro, c16, cgenie, dragon, electron, einstein, enterprise,
jukebox, jupace, lynx, m5, msx, mtx, mz, oric, pcw, pet, samcoupe, sorcerer, svi, trs80, vic20, vtech, and zxspectrum.

## Where it comes from

The header and implementation are ported from BizHawk's
`src/BizHawk.Emulation.Cores/Sound/BandLimitedSynth.cs`; the implementation also derives `RemoveDC` from
`src/BizHawk.Emulation.Cores/Sound/AY391x.cs`. The kernel has the same BizHawk origin.

## Tests

Dedicated public-interface coverage is in `src/devices/sound/synth/tests/band_limited_synth_tests.cpp`; machine audio and
determinism tests also exercise the shared output path.

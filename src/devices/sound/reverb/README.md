# Reverb

`Freeverb`: a stereo reverb for listening, used by the jukebox only (docs/jukebox.md §7a). It works on
finished interleaved s16 audio, in place: eight damped comb filters in parallel, then four all-passes
in series, per side, the right side's delays 23 samples longer. Delays are scaled from 44.1 kHz to the
output rate. Plain float arithmetic in a fixed order, so an export repeats exactly; it is never part
of a machine's state.

**Origin:** written from the structure and tuning constants of Freeverb by Jezar at Dreampoint (2000),
which its author released into the public domain. No code was copied.

Tests: `tests/freeverb_tests.cpp`, and `src/cores/jukebox/tests/vgm_tests.cpp` ("Jukebox reverb").

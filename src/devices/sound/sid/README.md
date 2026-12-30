# SID (MOS 6581, CSG 8580)

The C64's sound chip, which a SAM Coupé's Quazar SID interface will also use later.
- **`sid.{h,cpp}`:** Vitrine's wrapper (`devices::Sid`). It is set up once from a `Config` (the chip, the
  filters' curves, the combined waveforms, the 6581's capacitors, the clock and the sample rate). It is
  clocked in batches of cycles, and makes 16-bit mono samples at the host's rate (two-pass sinc
  resampling). It also syncs its state.
- **`residfp/`:** libresidfp, ported. The emulation itself: the waveform generators with their combined
  waveforms, the envelopes, the 6581's and 8580's filters (op-amp models, fitted to measured chips),
  the DACs, the external filter, the resampler.
- **Tests:** `tests/sid_tests.cpp`.

## Where it comes from

**libresidfp** (github.com/libsidplayfp/libresidfp) at commit `c179138` (2026-10-13), from `src/`. It is
GPL-2.0-or-later, © Dag Lem, Antti Lankila and Leandro Nini; see THIRD-PARTY-NOTICES.

Each ported file keeps its notice and gains a `Derived from:` line. Vitrine's changes:
- **Includes and namespace:** includes are rooted at `src/`; the namespace is `vitrine::devices::reSIDfp`.
- **`siddefs-fp.h`:** written from its `.in` template with the configure results (C++20, inlining on, no
  branch hints).
- **No threads:** the filter models' tables (`FilterModelConfig6581`/`8580`) are built in turn, not on six
  threads, since a core starts no threads. They are built once, when the first SID of each kind is made.
- **State:** `State::sync_state` (in `state_sync.cpp`, Vitrine's own) syncs every field `State::saveState`
  copies, field by field, plus the output noise generator (`Noise`, now a friend of `State`).
  `saveState`'s `memcpy` of a struct would put its padding bytes in the state.
- **The resampler's step** is in 2^-24ths of a cycle. Upstream's 1024ths, rounded down in each of its two passes, made up to
  0.035% too much sound, over a second an hour: a long recording's sound would run late.
- **Speed:** the inner loop knows which filter it has, so that nothing in it is a virtual call (the integrators' `.cpp` files went
  into their headers for it), and works in blocks of cycles. The envelopes go first in each block: between two steps only the
  rate counter moves, and a table of its sequence says where it will be. The output is upstream's to the bit.
- **Not ported:** the public `residfp/residfp.{h,cpp}` façade, `version.cc`, and the resampler's test
  program. Vitrine calls `SID` directly.

**Its own target.** `vitrine_sid` is built at the compiler's default warnings rather than Vitrine's
(`vitrine_target_defaults`), since the ported code keeps upstream's style. The wrapper hides `SID.h`
behind a pImpl, so no Vitrine translation unit compiles libresidfp's inline headers.

## Determinism

- **Run time:** integer arithmetic, apart from the voices' DAC outputs and the mixer (`float`), which
  libresidfp computes the same way every run.
- **Construction:** the tables (op-amp, DACs, resampler FIR) are computed in `double` from `exp`, `log`
  and the like, once per settings.
- **Across compilers:** a C library's last bit could differ, which would change the sound, never what the
  CPU reads: OSC3, ENV3 and the paddles are integer. Checked 2026-10-30: the `[.sid-digest]` test's samples
  are the same on MSVC (release and debug), GCC 13 and Clang 18.

## Presets

The 6581 is libresidfp's measured chip, a 6581R4AR 0687 14 (its op-amp curve); the curve and range
settings at 50 give it. The 8580 is its CSG 8580R5 fit. A preset for the "R3 4885" chip, which other
emulators offer, waits for published parameters for libresidfp's model.

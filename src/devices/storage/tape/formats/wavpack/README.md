<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# WavPack recordings (`.wv`)

A tape kept as a WavPack-compressed recording (TOSEC keeps some Oric tapes so). `is_wavpack` knows one by its
`wvpk` block header; `wavpack_to_wav` decodes it with **libwavpack** (David Bryant's, BSD-3-Clause, from vcpkg; listed in
`THIRD-PARTY-NOTICES.md`) into an ordinary 16-bit PCM WAV, every channel kept, which `read_wav` then
turns into the tape's pulses. `read_tape` does both, so any core whose tape slot takes `.wv` reads them.

Written for Vitrine (2026-12-12); only the decoder library is third-party. Tests: `wavpack_tests.cpp` in
`../../tests` (a recording decoded to the same samples it was made from) and the Oric's TOSEC `.wv` tapes (local).

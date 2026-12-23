<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Tape image formats

Shared tape-image readers and writers for TAP, TZX, PZX, CSW, WAV and UEF, plus CAS
formats for Dragon/CoCo and MSX, Spectravideo CAS, Radio-86RK variants and C64 TAP.
Images are converted into timed tape blocks used by the shared tape deck.

Used across the Spectrum, Amstrad CPC, BBC Micro, Electron, Atari 8-bit, C64, C16,
Oric, MSX, Spectravideo, Dragon/CoCo, TRS-80, APF and many other tape-capable cores.
Individual implementations are ported from BizHawk, MAME or beebjit where their source
headers state that origin; the dispatch and shared format API are Vitrine code.

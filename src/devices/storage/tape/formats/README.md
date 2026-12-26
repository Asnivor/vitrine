<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Tape image formats

Shared tape-image readers and writers for TAP, TZX, PZX, CSW, WAV and UEF, plus CAS
formats for Dragon/CoCo and MSX, Spectravideo CAS, Radio-86RK variants, C64 TAP, the
Elektronika BK's BIN, the NewBrain's BAS and DAT, the A 5105's BAS, and the
`.kim` files of the KIM-1 (`kim_tape/`). `hti/` is another kind: an HP DC100 cartridge's two tracks of words
(MAME's HTI), which the HP-85's tape unit (`../hp1ma6/`) reads and writes a bit at a time. `pc_tape/` only reads what an IBM PC's tape holds.
Images are converted into timed tape blocks used by the shared tape deck.

Used across the Spectrum, Amstrad CPC, BBC Micro, Electron, Atari 8-bit, C64, C16,
Oric, MSX, Spectravideo, Dragon/CoCo, TRS-80, APF and many other tape-capable cores.
Individual implementations are ported from BizHawk, MAME or beebjit where their source
headers state that origin; the dispatch and shared format API are Vitrine code.

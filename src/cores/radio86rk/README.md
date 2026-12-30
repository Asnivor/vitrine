<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Radio-86RK core

The Partner 01.01 is in `partner.cpp`, on the shared machine parts; the rest is about the others.

The Radio-86RK (32K and 16K), Mikrosha and Apogey BK-01: Intel 8080 at 16 MHz / 9, 8255 PPI keyboard
and cassette, 8275 CRT controller (16 MHz / 12 character clock, 78 x 30 characters in a 50 Hz frame)
driven through the 8257 DMA controller's channel 2, character generator, the speaker (8253 on the Apogey and the Mikrosha, INTE on the
Radio-86RK),
and the RK/.rkm/.rka/.gam/WAV/CSW cassette on a `TapeDeck` with monitor `I`/`O` loading/recording and
loader acceleration. See [docs/radio86rk.md](../../../docs/radio86rk.md) for the machines, hardware,
firmware, controls, tests and open items.

The core is a Vitrine implementation using MAME's `radio86.cpp`, `mikrosha.cpp`, `apogee.cpp` and
`rk_cas.cpp` (BSD-3-Clause) as references; shared devices live in `src/devices/cpu/i8080`,
`src/devices/video/i8275` and `src/devices/io/i8257`.

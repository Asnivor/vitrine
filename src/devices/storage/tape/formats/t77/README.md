<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# T77

FM-7 cassette waveform reader based on Barry Rodewald's MAME fm7_cas.cpp.
After the 16-byte signature, big-endian words give a level and a 15-bit
duration at 110250 Hz. The deck receives one continuous block. Recording
exports as CSW. There is no T77 writer or file catalogue.

<!-- SPDX-License-Identifier: MIT AND GPL-3.0-or-later -->

# WAV tape

Reads tape recordings as sampled audio, adapting to level, DC drift and recording duration, and
converts them to shared tape pulses. It is used by many cassette and DAT-style cassette cores,
including Spectrum, CPC, BBC Micro, Electron, Jupiter Ace, ZX81 and the MZ family.

The channels of a stereo recording are averaged when they carry the same signal, at whatever levels. When they don't, the stronger one is read:
APF's tapes have the program on the left track and something else on the right.

Derived from: BizHawk `src/BizHawk.Emulation.Cores/Tapes/WavTapeDecoder.cs`.

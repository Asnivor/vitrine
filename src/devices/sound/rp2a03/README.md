<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Ricoh 2A03, the sound

`Rp2a03Sound`: the half of the Famicom's processor chip that isn't a 6502 (`cpu/m6502`, `Ricoh2A03`): two pulse voices with sweep and envelope, a triangle,
noise, and samples of one bit a step that the chip fetches from the program's memory. `ApuPulse` is the pulse by itself, which Nintendo's MMC5 has twice
more. The 2A07 of the European consoles has other periods.

Written for Vitrine from the descriptions on nesdev.org.

- `tick()` is a cycle of the processor's. The lengths and envelopes go by the chip's own frame of four or five steps.
- `wants_sample()` asks the machine for a byte, which halts the processor for it (`take_sample`).
- `level()` mixes the voices as the chip's two resistor ladders do, which isn't a sum: loud samples make the triangle and noise quieter.

`tests/` has `[rp2a03]`.

# General Instrument SP0256

The narrator speech processor, with the AL2 allophone ROM in the Amstrad SSA-1 and the Dk'tronics
speech synthesiser (the CPC), Blue Alpha's VoiceBox (the SAM Coupé) and Currah's MicroSpeech (the Spectrum): a microsequencer running the ROM's
allophone programs into a twelve-pole filter, with the LRQ and SBY handshake lines kept apart. The chip is in
`sp0256.{h,cpp}`. The AL2 ROM is Microchip's and is not shipped.

`sp0256_clocked.h` puts the chip on a machine's bus: it runs on its own clock against the CPU's cycles, steps each
output sample into the machine's stereo synth at the cycle it falls, and takes an allophone written to an idle chip
after the latch's delay (32 chip clocks). The machine decodes its ports and lays out its status byte. Its clock can change mid-frame
(`set_clock`: the MicroSpeech's two intonations).

`Wiring::buffer` adds General Instrument's SPB640, the Intellivoice's: 64 words of ten bits at the chip's address 1800h, into which software
puts speech of its own while the chip's ROM jumps there. After MAME's `sp0256.cpp`.

## Where it comes from

- **Ported from CPCHawk's `Sp0256.cs`**, the author's own work, written from the SP0256
  application manual and MAME's `sp0256.cpp`.
- **The microsequencer's data-format tables** (`kDataFormat`, `kDataFormatIndex`) are MAME's, as they
  stand: `src/devices/sound/sp0256.cpp`, BSD-3-Clause, copyright-holders Joseph Zbiciak and Tim Lindner
  (`licenses/MAME-sp0256-BSD-3-Clause.txt`, THIRD-PARTY-NOTICES).
- **Tests:** the CPC core's `cpc_peripheral_tests.cpp` (from CPCHawk's CpcSpeechTests) and the SAM's VoiceBox test
  in `samcoupe_tests.cpp`, the Spectrum's `currah_tests.cpp`; they need the AL2 ROM locally.

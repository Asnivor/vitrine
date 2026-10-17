# General Instrument SP0256

The narrator speech processor, with the AL2 allophone ROM in the Amstrad SSA-1 and the Dk'tronics
speech synthesiser: a microsequencer running the ROM's allophone programs into a twelve-pole filter,
with the LRQ and SBY handshake lines kept apart. The chip is in `sp0256.{h,cpp}`. The AL2 ROM is
Microchip's and is not shipped.

## Where it comes from

- **Ported from CPCHawk's `Sp0256.cs`**, the user's own work in AIHawk, written from the SP0256
  application manual and MAME's `sp0256.cpp`.
- **The microsequencer's data-format tables** (`kDataFormat`, `kDataFormatIndex`) are MAME's, as they
  stand: `src/devices/sound/sp0256.cpp`, BSD-3-Clause, copyright-holders Joseph Zbiciak and Tim Lindner
  (`licenses/MAME-sp0256-BSD-3-Clause.txt`, THIRD-PARTY-NOTICES).
- **Tests:** the CPC core's `cpc_peripheral_tests.cpp` (from CPCHawk's CpcSpeechTests; they need the AL2
  ROM locally).

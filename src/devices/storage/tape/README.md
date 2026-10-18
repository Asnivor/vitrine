# Tape

A cassette deck and the tape image formats, shared by the Spectrum, the CPC and the BBC Micro.

| Folder | What | Origin |
|---|---|---|
| `tape_block.*` | `TapeBlock`: a block as pulse periods (3.5 MHz T-states) with levels, its payload and description | BizHawk `Tapes/TapeDataBlock.cs`, `TapeCommand.cs` |
| `deck/` | `TapeDeck` (play, stop, rewind, skip; the EAR level from the CPU cycle count) and `TapeHost`, what it needs from the machine | BizHawk `Tapes/TapeDeck.cs`, `ITapeHost.cs` |
| `formats/tap/` | `.tap` | BizHawk `Computers/SinclairSpectrum/Media/Tape/TAP/TapConverter.cs` |
| `formats/tzx/` | `.tzx` and `.cdt`, every block type including generalized data, CSW and control flow (loops, jumps, calls) | BizHawk `.../Tape/TZX/TzxConverter.cs` |
| `formats/pzx/` | `.pzx` | BizHawk `.../Tape/PZX/PzxConverter.cs` |
| `formats/csw/` | `.csw` v1 and v2 (RLE, Z-RLE via miniz) | BizHawk `.../Tape/CSW/CswConverter.cs` |
| `formats/wav/` | `.wav` recordings, sliced with adaptive thresholds | BizHawk `Tapes/WavTapeDecoder.cs` (the shared decoder, which the CPC uses; the Spectrum's older WAV converter is not ported) |
| `formats/uef/` | `.uef` (gzipped or not), the Acorn machines' tapes, as the FSK signal they carry: a 1 is two cycles of 2400 Hz and a 0 one of 1200 Hz at 1200 baud (four times as many at 300), with carrier tones, gaps, security cycles and the base frequency. Each data chunk is a block named by its BBC file and block number | Vitrine's own; which chunks matter and MakeUEF's parity mix-up (before V2.4) from beebjit's `tape_uef.c` (GPL-3.0) |

All MIT (BizHawk team) except UEF; changes GPL-3.0-or-later.

The deck resumes where its motor stopped rather than rewinding (the CPC firmware drops the motor
between records), and a `stop(false)` lets the gap between records survive a motor stop. Its state
(position, timing, level) is saved; the tape itself is media and is not.

Not yet ported: tape protection-scheme detection (`Tapes/TapeProtection.cs`), which only labels a
tape for display.

## Tests (`tests/`)

Synthetic images for each format, a deck that plays a tape back to its bytes through a ROM-style
edge decoder, motor resume, and savestates. `[local]` also parses every tape in
`tests/data/local/tapes/` (not committed).

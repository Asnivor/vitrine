# Tape

A cassette deck and the tape image formats, shared by the Spectrum, the CPC, the BBC Micro and the C64.

| Folder | What | Origin |
|---|---|---|
| `tape_block.*` | `TapeBlock`: a block as pulse periods (3.5 MHz T-states) with levels, its payload and description | BizHawk `Tapes/TapeDataBlock.cs`, `TapeCommand.cs` |
| `deck/` | `TapeDeck` (play, stop, rewind, skip; the EAR level from the CPU cycle count) and `TapeHost`, what it needs from the machine | BizHawk `Tapes/TapeDeck.cs`, `ITapeHost.cs` |
| `hp1ma6/` | `Hp1ma6`: the HP-85's tape controller with its DC100 drive, which moves the tape itself and reads and writes it a bit at a time (not a `TapeDeck`) | MAME `src/devices/machine/1ma6.cpp`, `hp_dc100_tape.cpp` |
| `formats/hti/` | `.hti`: a DC100 cartridge's two tracks of words | MAME `src/lib/formats/hti_tape.cpp` |
| `formats/tap/` | `.tap` | BizHawk `Computers/SinclairSpectrum/Media/Tape/TAP/TapConverter.cs` |
| `formats/tzx/` | `.tzx` and `.cdt`, every block type including generalized data, CSW and control flow (loops, jumps, calls) | BizHawk `.../Tape/TZX/TzxConverter.cs` |
| `formats/pzx/` | `.pzx` | BizHawk `.../Tape/PZX/PzxConverter.cs` |
| `formats/csw/` | `.csw` v1 and v2 (RLE, Z-RLE via miniz) | BizHawk `.../Tape/CSW/CswConverter.cs` |
| `formats/wav/` | `.wav` recordings, sliced with adaptive thresholds | BizHawk `Tapes/WavTapeDecoder.cs` (the shared decoder, which the CPC uses; the Spectrum's older WAV converter is not ported) |
| `formats/uef/` | `.uef` (gzipped or not), the Acorn machines' tapes, as the FSK signal they carry: a 1 is two cycles of 2400 Hz and a 0 one of 1200 Hz at 1200 baud (four times as many at 300), with carrier tones, gaps, security cycles and the base frequency. Each data chunk is a block named by its BBC file and block number | Vitrine's own; which chunks matter and MakeUEF's parity mix-up (before V2.4) from beebjit's `tape_uef.c` (GPL-3.0) |
| `formats/x07_tape/` | The Canon X-07's `.cas` and `.k7`: the bytes of its `CSAVE`, as the signal | Vitrine's own; see its README |
| `formats/sorcerer_tape/` | The Exidy Sorcerer's `.tape` and `.tap`: its monitor's bytes, as files and as the signal | Vitrine's own; see its README |
| `formats/hector_tape/` | The Micronique Hector and Interact `.k7`/`.cin`/`.for` tapes: byte blocks as the ROM loader's pulse-width signal | MAME `src/lib/formats/hect_tap.cpp` (JJ Stacino, BSD-3-Clause); see its README |
| `recording/` | `TapeRecording`: a FLAC or WAV file's two tracks as they are, for the Sega AI Computer's tapes; its own FLAC reader | Vitrine's own; see its README |
| `analysis/` | `detect_tape_protection`: a Spectrum or CPC tape's loading scheme (Speedlock, Alkatraz, Paul Owens, Cassys, Opera Soft and some 30 more, or the ROM loader) from plaintext code in its blocks, their flag bytes and bit widths, and the pilot's width and length. For display only: the tape panel, `tape.loader()` and the remote `tape.blocks` | ported from the author's C# (`Tapes/TapeProtection.cs`) |
| `formats/c64tap/` | The C64's `.tap` (versions 0-2) as a datasette's pulses: each half of a pulse back to the exact cycle at either clock. Also the Commodore KERNAL's tape format (`cbm_tape`): encoding a file as SAVE does (PRG and T64 files load through the KERNAL from it), and decoding records to name the blocks. Its own README | Vitrine's own |

All MIT (BizHawk team) except UEF, C64 TAP and the detector; changes GPL-3.0-or-later.

**Recording (decision 20):** `TapeDeck::record()` takes the machine's tape output (`record_level`) as a block of
pulses, marked `recorded`, put in at the head when it stops. Recorded blocks are kept in the deck's state with their
places. `tape_signal` flattens a tape to its runs of level, and `write_csw` and `write_c64_tap` write a whole tape
out as a CSW (v2, RLE, 352.8 kHz) or a C64 TAP (v1): Vitrine's own code. CSW samples become 3.5 MHz tape T-states exactly
(the deck's unit and the WAV reader's), from the running total.

The deck resumes where its motor stopped rather than rewinding (the CPC firmware drops the motor
between records), and a `stop(false)` lets the gap between records survive a motor stop. Its state
(position, timing, level) is saved; the tape itself is media and is not.

## Tests (`tests/`)

Synthetic images for each format, a deck that plays a tape back to its bytes through a ROM-style
edge decoder, motor resume, and savestates. The detector's rules each on a synthetic block carrying
its signature (`tape_protection_tests.cpp`). `[local]` also parses every tape in
`tests/data/local/tapes/` (not committed).

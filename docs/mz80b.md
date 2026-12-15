<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp MZ-80B / MZ-2000

The `mz80b` core runs all three original IPLs. Each boots the TOSEC version of Ascend
for its hardware. MZ-1Z002 V1.0A loads on the MZ-2000 and MZ-2200, accepts
`PRINT 6*7` and prints 42. The MZ-80B tests use a copy of the interpreter
adapted for its different text page. No native MZ-80B BASIC was available.

## Starting the machine

Choose MZ-80B, MZ-2000 (default) or MZ-2200 under Model. The IPL asks you to
make the cassette ready. Insert a machine-code MZT in the cassette slot.
Insertion arms playback for the IPL. There is no resident BASIC. Reset
returns to the IPL. Power also clears memory.

The 80B and 2000 use a green monitor. The 2200 uses a colour television.
The keyboard includes ten function keys, a number pad and the cursor keys.
Return is CR, Escape is BREAK, Left Alt is GRPH and Right Alt selects RVS
on the 80B or KANA on the Japanese keyboards. Shift with the colon key
(PC apostrophe) gives the multiplication sign.

To record, insert a blank cassette, enter a program and type `SAVE "T"`.
Press Record Tape at SET TAPE. Let BASIC finish writing before pressing
Stop Tape. Export the recording as CSW. Insert the saved file, type
`LOAD`, press Play Tape and wait for Ready before typing `RUN`.

## Hardware

The Z80 runs at 4 MHz. Fields are 60 Hz with 262 lines, each 910 dots
including blanking. The 640 by 200 active picture sits inside a 4:3 frame.
Text has 25 rows of 40 or 80 characters. The character ROM shifts bit 7
first. Graphics shift bit 0 first. Active display holds a video access
until horizontal blank. A scanline uses the registers at its start.

| Address | During IPL | After PC1 rises |
|---|---|---|
| 0000–07FF | IPL | RAM |
| 0800–7FFF | Open bus apart from the 80B overlay | RAM |
| 8000–FFFF | First 32 KiB of physical RAM | Upper 32 KiB of RAM |

PA7 on the Z80 PIO enables the video overlay. On the 80B, PA6 low maps
text at D000–DFFF and the selected graphics page at E000–FFFF. PA6 high
moves both down 32 KiB. On the later models PA6 high selects text at
D000–DFFF and PA6 low selects a graphics plane at C000–FFFF. Bank zero
leaves this window undriven.

| Port | Function |
|---|---|
| E0–E3 | 8255. PA drives rewind, fast forward, play, stop and reverse video. PB reads BREAK, tape signal, presence, recording, end and vertical blank. PC controls recording data, IPL and RAM restart, the speaker and video gate. |
| E4–E7 | 8253. Counter 0 takes 31.25 kHz and feeds counter 1, which feeds counter 2. |
| E8–EB | Z80 PIO, A data/control then B data/control. PA0–4 select keyboard contacts, PA5 selects 80 columns. PB reads active-low keys. |
| F0–F3 | Pulse the first two timer gates. |
| F4–F7 on 80B | Select one of two 320 by 200 graphics planes for the CPU and enable each for display. |
| F4–F7 on 2000/2200 | Background, text ink and priority, visible plane mask and CPU bank. The three 640 by 200 planes are blue, red and green. |

The 8253 keeps time. The speaker is driven by PC2 through StereoSynth,
as on MAME's B-series machines. The clock, transport, keyboard selector,
video registers, memory and CPU are in states. Debugging exposes RAM,
System Bus, VRAM, GVRAM and IPL ROM, registers, Z80 disassembly, tracing
and execution, step, port-write and data-access hooks.

## Media and decisions

The shared Sharp encoder uses MAME's MZ80B_PARAMS timings. Short and
long cycles occupy 16 and 32 samples at 48 kHz. The header and payload
have separate leaders, marks, duplicate copies and population counts.
`accelerate` defaults on. The IPL runs through its motor check and
resumes after reading the block. WAV and CSW always play as signals.

All three local TOSEC MTW files (Card Freak, Carry Soft PP-1 side B and
Front Line) have a 128-byte MZT header, its declared payload and then
a complete RIFF WAVE recording (22,050 Hz unsigned 8-bit mono). The WAV
starts at 896 or 5504. Only the MZT part is eligible for acceleration.
The recording is left for the program's own reader.

## Firmware

Local MAME split sets, checked with sha1sum. No ROM is bundled.

| File | Use | SHA-1 |
|---|---|---|
| mz80b_ipl.rom | MZ-80B IPL | `d2b8167cc77ad023a807198993cb5e7a94c9e19e` |
| mz80b_mzfont.rom | MZ-80B characters | `99b206af5c9845995733d877e9e93e9681b982a8` |
| mz2000_mz20ipl.bin | MZ-2000 IPL | `692814ffc2cf50fa8bf9e30c96ebe4a9ee536a86` |
| mz2200_mz2200ipl.bin | MZ-2200 IPL | `6b1f0620945c5492475ea1694bd09a3fcf88549d` |
| mz2000_font.bin | Both later models, hand-made BAD_DUMP | `6adcdab9e4647429dd8deb73146264746b5eccda` |

## Tests and limits

`[mz80b]` exercises Ascend and replay, a short IPL load with acceleration
on and off, BASIC typing and SAVE to CSW followed by NEW, LOAD and RUN.
The test copy for the 80B changes byte 0081 of the MZ-1Z002 payload
from 40 to 00 so its initial PIO setup selects text at D000.
This does not make 2000 graphics software compatible with the 80B.
The core does not change inserted software. All three 600-frame WAVs
contained 480000 stereo frames at 48 kHz.

The optional disk controller and colour expansion for the 80B are absent.
Transport winding is approximated with block changes. APSS, mechanical
delays, exact raster timing and full MTW game compatibility remain open.

## References

MAME src/mame/sharp/mz2000.cpp, BSD-3-Clause, Angelo Salese with thanks
to Tomasz Slanina, and src/lib/formats/mz_cas.cpp, BSD-3-Clause,
Nathan Woods. See [notices](../THIRD-PARTY-NOTICES.md) and the
[work log](sharp-progress.md).

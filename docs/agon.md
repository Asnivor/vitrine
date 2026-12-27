<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Agon Light

Bernardo Kastrup's open computer of 2022 (The Byte Attic): an eZ80 that runs programs, and an ESP32 that makes the picture
and the sound and has the keyboard. Core `agon`, in `src/cores/agon`. Models: the Agon Light, Olimex's AgonLight2 (2023) and
Heber's Agon Console8 (2023), which run the same programs.

## Status

Boots MOS 3.0.2 to its prompt, and runs programs in BBC BASIC and machine code from SD cards and from single files.

| Part | State |
|---|---|
| eZ80F92 at 18.432 MHz | both memory modes, with the times of the `ez80` crate, which its authors measured on the board (`devices/cpu/ez80`) |
| What is on its chip | timers, three ports, two serial ports, SPI, I2C without devices, watchdog, the 8K of RAM (`devices/io/ez80f92`) |
| Memory | 512K, which repeats where nothing else is; 128K of flash with its wait states |
| ESP32's program (agon-vdp 2.16.0) | written again as C++ that runs on the emulated clock: every screen mode, text, windows, drawing, bitmaps, sprites, the buffers' commands with their arithmetic and programs, fonts, contexts, teletext, variables, the clock |
| Sound | up to 32 channels: the waveforms, samples, volume and frequency envelopes |
| Keyboard | a UK PC keyboard on PS/2, and the ESP32's other layouts by its own command |
| Mouse, two joysticks | as on the Console8; on the others they go to the pins at the side |
| SD card | SPI; written to in memory, and saved when Vitrine saves the medium |

The lag count is always 0, because the ESP32 looks at the keyboard all the time.

## Loading

| File | What happens |
|---|---|
| `.img` | an SD card. MOS carries out its `autoexec.txt`, `autoexec.obey` or `!boot.obey` |
| `.bin` | machine code with MOS's header ("MOS" at &40). It is put on a card with an `autoexec.txt` that loads and runs it. A command of MOS's own kind (for &0B0000) is loaded there |
| `.bas`, `.bbc` | BBC BASIC, as text and as BASIC keeps it. The card gets `bbcbasic.bin` as well. Because BASIC takes a name of one word only, a name with spaces gets a copy without them |
| `.zip` | every file of it goes on the card, and the program is started in its own folder, where it finds its data |

`cores/agon/programs` makes the cards with `devices/storage/sd_card/fat32_card`.

## Timing

The eZ80's clock is the machine's. The two processors run in turns of 160 clocks, which is a character's time on the line
between them (1,152,000 bits a second); the eZ80's serial port is looked at after every instruction. A frame is the ESP32's,
so its length changes with the screen mode, and with it the refresh rate. The ESP32's commands take no time but for what
waits for a frame: a real one is slower with much to draw, in ways that nobody has measured well enough to copy.

## Different from the machine

- The ESP32's program is not run: it was written again from its source. Its version is 2.16.0, whatever MOS is.
- Conditions in the buffers' commands compare plain values, as their documentation says.
- A sprite whose bitmap has been deleted shows nothing; the ESP32 reads freed memory.
- A mouse's resolution and scaling can be set and read back, and change nothing.
- Setting the clock takes the month back by one, as the original does.
- Not there: the terminal mode, the ZDI debugger, file transfer over the line, the updater, tile layers, the copper, the
  printer and the debugging port; variables &26C to &26F. Flash programming and the eZ80's own clock with its battery.
- A card isn't found when the machine starts without one, and MOS says "Could not find path"; it does that on the board too.

## Firmware

| Id | What | |
|---|---|---|
| `agon.mos` | Agon MOS 3.0.2 | shipped (`firmware/agon`), MIT |
| `agon.bbcbasic` | BBC BASIC for Agon 1.06 | shipped, zlib licence |

## What was run

Chuckie Egg (Christian Pinder's), Nova Star, Munchman, and from TOSEC: Cross Bomber, Chase, Horde, Shoot, Snake and Verbix,
Shuriken, Stinger, Agon Z80 Forth, and the commands comp, disassemble, font, memdump, memfill, more and nano. They are in
`tests/data/local/agon`, never committed.

## Tests

`src/cores/agon/tests`: the ESP32's program by itself (`vdp_tests.cpp`) and the machine (`agon_tests.cpp`), which needs no local files.
`tests/roms/agon` is our own program for the eZ80's flash: the memory, twenty modes, each waveform, each key.

## Open

- Cards for the launcher: no free photograph was found. The makers' own pictures are under a licence that asks for "Agon" in
  the name of what uses them.
- BBC BASIC 3 for the eZ80's 24-bit mode isn't put on a card by itself; a card or a zip that has it works.
- A real board to compare the drawing's speed with.

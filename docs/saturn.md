<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega Saturn

Core `saturn`, in `src/cores/saturn/`: Sega's console of 22 November 1994. Five models: Sega's for America, Europe (PAL) and Japan, Hitachi's
HiSaturn and Victor's V-Saturn. The last two differ from the Japanese one by their BIOS alone.

## The machine

| Part | Where |
|---|---|
| two SH-2 (SH7604) at 26.8 or 28.6 MHz, with 1M of fast and 1M of slower RAM | `devices/cpu/sh2`, `saturn.cpp` |
| SCU: interrupts, three transfers, two timers, a processor for geometry | `devices/soc/saturn_scu` |
| VDP1: sprites and polygons into two frame buffers | `devices/video/saturn_vdp1` |
| VDP2: four scrolled planes, two turned ones, the picture's timing | `devices/video/saturn_vdp2` |
| SCSP: 32 slots, a signal processor, timers | `devices/sound/scsp` |
| 68EC000 beside it at 11.3 MHz, on 512K | `sound_board.*` |
| the CD block, by its commands | `devices/storage/optical/saturn_cd` |
| SMPC: the clock, the pads, resets, 4 bytes that the battery keeps | `manager.*` |
| what plugs into the two ports | `controllers.*` |
| the slot on the top | `cartridge.h` |

**The two SH-2s share a bus.** One may be up to 128 clocks ahead of the other while it has all that it needs in its cache. Before it uses the bus
the other gets as far, so each sees what the other wrote at its time and waits for its turn. In the work memory it may use the bus up to 64
clocks early (`bus_times.h` keeps the last turns, so the one behind finds its gap): the two then stop for each other less often, and a game sees no more
than if one program had begun a moment sooner. `TAS` keeps the bus from its read to its write:
*Virtua Cop* hangs without that. The 32X does the same (`docs/megadrive.md`).

Time is in the SH-2s' clocks. Their rate changes with the picture's width: the slower one for 320 dots, the faster for 352. The map is at the
head of `saturn.cpp`.

**Speed.** The two processors mostly wait, for the picture or for each other. `Sh7604` passes over such loops to the same clock
(`devices/cpu/sh2/README.md`), unless a debugger watches. The rest of their programs is translated into the host's instructions
(`Sh7604Recompiler`, the setting "Recompiler", on from the start), which changes nothing that the console does. So is the program of the sound chip's DSP (`ScspDspCode`). The VDP2 draws planes at their own size eight dots at a time.

The picture is drawn by a thread of its own (the setting "Second processor for the picture", on from the start, where the computer has four
processors or more). `SaturnVdp2` keeps the time, the registers and the memory. It tells `SaturnVdp2Picture` of each write and each line
in turn, by `OrderedWorker`, and the picture is drawn from a copy of the memory that only these orders change. It also reads the
VDP1's frame buffer that is shown, which only changes in the blank lines: the machine waits for the thread before the first of them, and at each
picture's end. So neither the picture nor a state depends on how the threads run. On 31 December 2026 this made *Sega Rally* and *Virtua Fighter*
18% faster. On 1 January 2027 the early bus, writes that need no catching up and code that both processors share came on top. Of sixteen discs, pictures and sound stayed the same without the early bus; with it six differ for a picture or so, by a
slightly different moment.

The sound board, which is the SCSP with its memory and the 68EC000, has a thread of its own too (the setting "Another processor for the sound",
on from the start, where the computer has six processors or more: the window, the emulation and the picture are busy already). What the
console writes to it becomes an order in the queue (`sound_aside.h`). The console waits for the thread where it reads the sound memory, 25 to
130 times a picture, where it touches the interrupts' registers, and at each picture's end. The board's interrupt has to be
seen after every step, so while it is on, the board stays with the console. In *Virtua Fighter 2*, *Daytona USA* and *Virtua Cop* the sound program
switches it on. That is noticed where the console would wait, with the thread or without, so a state depends on neither the setting nor the computer.

The VDP1's dots are drawn by one more thread (the setting "Another processor for the sprites", on from the start, where the computer has six
processors or more). The thread has a second `SaturnVdp1` with a copy of the 512K, and goes through the same commands and writes in the same order.
The console's own one only works out how long each line takes (`time_line`), which needs the line's length, where it leaves the part that is drawn in
and, for a texture with codes that end a line, the texture. The console waits for the dots where the frame buffers change places, where a program
reads the buffer, and at each picture's end. A `[saturn_vdp1]` test compares time, dots and state of both ways over 1500 made-up lists.

All of the work of 1 January 2027 together, in pictures a second by the clock on the wall, in a heavy scene of each (200 frames, the middle of three
runs, on a Ryzen 7 5800X; held to six of its cores it was as fast):

| | before | with the sound's thread | and the VDP1's, and the rest |
|---|---|---|---|
| *Virtua Fighter* | 115 | 164 | 187 |
| *Sega Rally* | 123 | 185 | 222 |

Those are the core alone, in a test. `vitrine-cli run --speed-from 2400` on 300 frames of each has *Virtua Fighter* at 139 and *Sega Rally* at 158,
with rewind or without. Until the same day the program never gave the core its settings at the start, so it ran without the recompiler and the
threads, and *Sega Rally* had 102 (`Session::Session`).

**Origin.** Ported from Ymir @ d82da4045e (GPL-3.0-only); each file's head names the ones that it comes from. Ymir's repository gives the text of
GPL 3 without "or any later version", so these files are GPL-3.0-only. Its database of games (`src/ymir/db`) wasn't read or used, as part of it
comes from Mednafen, so its settings for single games are missing here. Saturn_MiSTer has no licence and wasn't read.

**BIOS.** Needed, one for each part of the world: `docs/firmware.md`. The core takes a file of any power of two up to 512K, which is how the
test ROM stands in for it.

**Discs** are cue sheets with their files, ISOs and CHDs. The BIOS shows its logo and then starts the disc, if it is a game for the console's
part of the world. Without a disc it shows its player for music CDs.

**The slot** holds one thing at a time. "Automatic" looks at the disc's first sector: a game that names RAM among its devices gets 4M if it is
Capcom's and 1M otherwise; all others get 512K of backup memory. A ROM cartridge (`.bin`) takes the slot's place whatever the setting says.

**Saved games.** 32K in the console and 512K on the backup cartridge, both kept by Vitrine for all games together. Each has a slot
for files of other emulators (`cores/shared/kept_memory.h`, `devices/storage/memory_card/saturn`). The console's settings
(language and so on) are kept too. New memories are formatted already, so the BIOS doesn't ask.

**Ports.** Each takes a control pad, the 3D pad, a wheel, one or two mission sticks, a mouse, a light gun, or the adaptor with six pads. The
frontend knows eight gamepads, so players 9 to 12 have no keys until the user gives them some.

## Checked

- `tests/roms/saturn`: our own BIOS stand-in and a disc: memories, the slot, the second SH-2, interrupts and timers, transfers, the SCU's
  processor, the 68000, a VDP1 list, a scrolled and a turned plane, the CD block with data and sound, two pads; without a disc the European model
  with a 3D pad and a mouse.
- `[saturn]`: a state's replay, and that local discs start. `[saturn_scu]`, `[saturn_cd]`, `[scsp]`, `[saturn_vdp1]`, `[saturn_vdp2]`: one or
  more tests of each device.
- Sixteen discs, 3600 pictures of each on 29 December 2026 with a few presses of Start: all reach their menus, demonstrations or first scenes, and the
  pictures look right. None was played for long, and the sound wasn't listened to.

## The bus's time

What a processor reads takes as long as the program "misctest" measured on a console. Writes are quicker, as Mednafen has them: 4 clocks to the
work memory, and a word for a video or sound chip is handed over in 2 and taken in while the bus is free again. The SCU's transfers write a word
to the VDP1 or VDP2 in every clock.

The VDP1 takes 16 clocks for a command, 12 for each line of a shape, one for a dot, six where the dot under it is read first, and about a fifth
on top, again as Mednafen has it. A processor that reads or writes the VDP1's memory while it draws
holds it up by 22 to 44 clocks for a word, Mednafen's figures, but never by more than the time since its last access. Mednafen does so for some
games only, because its processors run too fast without a cache; here it is so for all.

A frame buffer that is cleared in the blank lines is only cleared as far as their time goes: a clock for a word and eight more for each line,
Mednafen's figures, which is 197 lines of 320 dots on an American console. *Mr. Bones* covers its picture from line 190 on for this reason. Until
31 December 2026 our clearing stopped within line 189 and left a white line there.

Until 29 December 2026 writes took as long as reads and a transfer three times as long. *Panzer Dragoon*'s films were then cut to a strip of
four lines in every second picture: the game shuts half of the VDP2's memory to the picture while it copies a film into it, and the copy must be
done before the beam comes to the film. *Dragon Force* left its logo behind the opening when Start was pressed.

The 68EC000's reset output is wired to its own reset input, as Mednafen has it. *Sega Ages: OutRun* sends its first sound program the word "boot",
which that answers with a RESET instruction and an endless loop, to begin anew with the next program. Until 31 December 2026 the instruction did nothing
here, and the game waited for ever at Sega's logo.

Sega's SGL library shares its work between the two processors: the second one sorts the nearer half of the sprites. Before
each piece of work it empties its cache with a word to the control register, whose lower byte counts. As long as we
took the upper one, the second processor went on seeing the sprites of long ago, and *Dragon Force*'s title had none.

The right half of *Radiant Silvergun*'s title is black because the game draws it so: ship, emblem and black half are one picture of cells in the
VDP2's memory.

The CD drive takes a tenth of a second to another place on the disc and up to a second more across the whole of it, as Mednafen has it. *Batman
Forever* needs that: it has the second processor unpack its title picture while the next file is loaded over the packed one.

The SMPC reads its orders when the command comes. *Baku Baku Animal* ends its last report ("stop") while the next command is being worked on; read
at the end of the work, the stop took the place of the orders, and the game waited for ever.

The light gun plays *Virtua Cop*: it chooses the stage, and hits where it points at.

## Faults of the games

- *Guardian Heroes* may stay black when it starts (after "Story Mode", for one): about two starts in a hundred, seen with 64 presses at different
  moments. The program sets itself up with the interrupts held back, restarts the second SH-2 and lets the interrupts go. If the picture began
  just then, the first job goes out at once, 4000 clocks after the restart. The second processor needs 17,000 for its BIOS, and the job's signal,
  an interrupt that nothing clears yet, holds it for good. Press Start at another moment.
- *Baku Baku Animal* goes back to the console's player if Start is pressed at the caption before its first film: it stops a film that it hasn't
  opened yet, and its answer to any such error is to leave.

## Open items

In the issue tracker, under [`core: saturn`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+saturn%22).

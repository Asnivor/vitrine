<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super Famicom and Super Nintendo (`snes`)

Nintendo's console of 1990: a 65C816, two picture chips, and a sound unit with a processor of its own.

## The models

| Model | What sets it apart |
|---|---|
| Super Nintendo (America) | 262 lines, 60.10 Hz; the region that American cartridges look for |
| Super Nintendo (Europe) | 312 lines, 50.01 Hz |
| Super Famicom (Japan) | the Japanese region |
| New-Style Super NES (America), Super Famicom Jr. | the smaller consoles of 1997 |

No firmware is needed. The sound unit's boot program is replaced by one of our own; with `spc700.rom` the real one is used.

## The machine

- Everything counts the crystal's 21.477 MHz (21.281 in Europe). The processor chip is [`devices/soc/s_cpu`](../src/devices/soc/s_cpu/README.md), the
  picture [`devices/video/snes_ppu`](../src/devices/video/snes_ppu/README.md), the sound
  [`devices/soc/snes_sound`](../src/devices/soc/snes_sound/README.md).
- 128K of RAM at 7E0000, its first 8K in the banks 00 to 3F and 80 to BF as well, and one byte at a time through the registers 2180h to 2183h.
- A frame ends as the picture does.

## Cartridges

`.sfc`, `.smc`, `.swc`, `.fig` and `.bin`, with or without a copier's 512 bytes. The header is looked for in the places of the four maps (LoROM, HiROM and
their large forms) and the likeliest one is taken. RAM with a battery is saved for each cartridge.

Some old files of Pilotwings and other games with a DSP-1 were changed to look for the chip at 6000h, where the floppy
disk copiers had it. A cartridge with that chip whose ROM doesn't add up to its checksum has the chip there as well.

The chips that some cartridges have:

| Chip | Where | Its program |
|---|---|---|
| DSP-1 to DSP-4 (NEC uPD7725) | Super Mario Kart, Pilotwings, Dungeon Master, SD Gundam GX, Top Gear 3000 | needed: `dsp1b.bin` (or `dsp1.bin`), `dsp2.bin`, `dsp3.bin`, `dsp4.bin` |
| ST010, ST011 (NEC uPD96050) | F1 ROC II, Hayazashi Nidan Morita Shougi | needed: `st010.bin`, `st011.bin` |
| ST018 (ARM60) | Hayazashi Nidan Morita Shougi 2 | needed: `st018.bin`, the 128K of its program and then the 32K of its data |
| Super FX | Star Fox, Yoshi's Island, Doom | in the cartridge's ROM |
| SA-1 | Super Mario RPG, Kirby's Dream Land 3 | in the cartridge's ROM |
| Cx4 (Hitachi HG51B) | Mega Man X2, Mega Man X3 | needed: `cx4.bin`, a table; its program is in the cartridge's ROM |
| S-DD1 | Star Ocean, Street Fighter Alpha 2 | in the cartridge's ROM |
| SPC7110, one with Epson's clock | Far East of Eden Zero, Super Power League 4, Momotaro Dentetsu Happy | in the cartridge's ROM |
| OBC1 | Metal Combat | none |
| MCC | the Satellaview's cartridge | the cartridge itself, see below |
| Sharp's clock | Daikaijuu Monogatari II | none; both clocks begin on the first of January 1995 and go by the console's time |

| MSU-1 | games changed by their players for CD-quality music or video | files beside the ROM: `<game>.msu` and the music, `<game>-<number>.pcm` |

The MSU-1's files may also be in one zip with the ROM. They are held in memory, 1.5 GB at most, and a movie or a state needs them as they were. The
chip answers at once: its two "busy" marks are never set.

A chip's program can also stand at the end of the cartridge's image. The slot says which chip a cartridge lacks.

Two more slots take the small cartridges that go into others:

- Game Boy cartridges (`.gb`, `.gbc`, `.sgb`) into the Super Game Boy, see below.
- Bandai's Sufami Turbo (`.st`): one or two of its cartridges, each with its own RAM. Without a cartridge in the console the Sufami Turbo itself goes in,
  if `sufami.sfc` is there.
- The Satellaview's memory packs (`.bs`), a flash memory whose changes are saved like a battery's: into the Satellaview's cartridge (`bsx.sfc`, in the
  same way) or into a game with a slot for one. The receiver gets no broadcasts, only a clock that begins at midnight.

## The Super Game Boy

Nintendo's cartridge of 1994 with a Game Boy inside. A Game Boy cartridge in the slot for small ones brings it along, if `sgb.sfc` is there; with the
setting "Super Game Boy 2" it is the later one (`sgb2.sfc`), whose Game Boy has a crystal of its own and so the right speed. The first one's runs 2.4%
fast.

- The Game Boy's chip is the one of the [`gameboy`](gameboy.md) core, as the models that these two have. Its picture and buttons go through Nintendo's ICD2
  (`src/cores/snes/super_game_boy.h`), and the console's own program draws the frame, the colours and the menus.
- Both of its boot ROMs send the cartridge's header to the console. Without them the ICD2 is given the same six messages, and the game starts right after.
- The Game Boy sees a change of its buttons at once, also when it doesn't choose them anew (ares and bsnes wait for that).
- Games for the Color alone say so, as on the real one.
- How loud the Game Boy is against the console's own sound isn't measured.
- The second one's link cable and its light, and the debugger's look at the Game Boy, are missing.

## Controllers

Each port takes a pad, the mouse, the Super Multitap (four more pads) or the Twin Tap (two one-button units); the second one also takes the Super Scope
and one or two Justifiers.

Epoch's Barcode Battler II goes into either port with its interface box ("Barcode Battler II", mostly the second). About ten Japanese games hear it, such as
Barcode Battler Senki and Doraemon 2 to 4. Type a card's digits with the number keys and press Insert to draw it through ("Barcode Swipe"). What the box
sends is from nocash's fullsnes, and Lupin III's own routine reads all three lengths of code from it; the reader itself has no dump and isn't emulated.
"Automatic" is a pad in each, and the mouse in the first one for Mario Paint.

## Open items

In the issue tracker, under [`core: snes`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+snes%22).

## Checked

- `tests/roms/snes`: a cartridge of our own: the memories, copies, product and quotient, a change of colour by HDMA, both interrupts, layers, objects, the
  turned layer, the sound unit with a program of its own, and every button of two pads.
- Far East of Eden Zero's own check of its cartridge finds the SPC7110, the RAM and the clock all right.
- `tests/roms/snes/sgb.asm` and `sgbgame.asm`: a Super Game Boy of our own and its game: the header's messages, the picture's rows, two players' buttons.
- `tests/roms/snes/msu.asm`: a game of our own for the MSU-1: its name, its data, a missing track, and a tone of 441 Hz. No game that its players changed
  for the MSU-1 has been tried yet.
- `[super_game_boy]`: the ICD2 by itself, mooneye's programs on both chips and games in both (local).
- `[snes]`: headers, maps and controllers by themselves; cartridges in every model (local). `[s_cpu]`, `[snes_ppu]`, `[snes_sound]`, `[spc700]`, `[s_dsp]`,
  `[upd7725]`, `[superfx]`, `[sa1]`, `[hg51b]`, `[sdd1]`, `[spc7110]`, `[rtc4513]`, `[bs_memory]`: the chips.

## Sources

- ares (ISC), commit 620acad1fa.
- Fullsnes, for the registers.

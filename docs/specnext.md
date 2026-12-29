# ZX Spectrum Next

Core id `specnext`: the Spectrum that SpecNext Ltd made in 2020 from the design of Victor Trucco and Fabio Belavenuto, with
an FPGA in the place of its chips.

## 1. Status

Works. NextZXOS starts from the official card, to its menu and its browser. Programs in `.nex` files start with or without that
card, and with the files that came with them. Tried on 2026-12-29 without the card: the `.nex` programs of the
official distribution, 25 of them, and those of section 6. All of them start. They were looked at as far as their title or
menu, *Red Planet* and *TX-1696* as far as the first level. The factory's test (`NEXTEST.NEX`) passes the memory and the DMA,
and says "CRC: FAIL"; what it sums wasn't looked into. What is missing is in section 7.

## 2. The machine

One model, `next`: the Next of the first Kickstarter campaigns with all of its 2 MB.

| Setting | Kind | Default | |
|---|---|---|---|
| `refresh` | sync | 50 | 50 or 60 Hz at power-on (register &05 bit 2) |
| `start` | sync | fast | How it comes to the card's operating system: at once, or through the boot ROM (section 5) |
| `joystick_1`, `joystick_2` | sync | Kempston 1, Sinclair 2 | What each socket is until a program sets it (register &05) |
| `volume`, `beeper_volume`, `dac_volume` | setting | 45, 40, 60 | |

## 3. The hardware as emulated

- **CPU.** The Z80N, the Z80 with further instructions of its own, at 3.5, 7, 14 or 28 MHz. At 28 MHz each read of memory takes a
  cycle more.
- **Memory.** Eight slots of 8K, each with any of 224 pages (registers &50 to &57). The ports of the 128, the +3, the
  Pentagon 1024 and the Profi page too. Layer 2 can be laid over the lowest 16K or 48K.
- **Timing.** That of a 48K, a 128K, a +3 (the default) or a Pentagon, at 50 or 60 Hz.
- **ULA.** Timex's second screen, its colours by line and 512 pixels; ULA+; ULANext; LoRes; scrolling and a window.
- **Layer 2.** 256x192 and 320x256 in 256 colours, 640x256 in 16.
- **Tilemap.** 40 or 80 columns by 32 rows, of 256 or 512 tiles.
- **Sprites.** 128 of 16x16 in 256 or 16 colours, up to eight times as large, turned, mirrored, and in groups.
- **Mixing.** The six orders and the two that add colours, the stencil, and Layer 2's colours that go in front.
- **Copper.** 1024 instructions. Its writes fall where the beam is, within a line too.
- **DMA.** Port &6B as the Next's own and &0B as Zilog's, with the prescaler and burst mode.
- **SD card.** On the SPI ports &E7 and &EB. The second socket is empty.
- **divMMC.** Its 8K of ROM and 128K of RAM come into the lowest 16K by port &E3, or by themselves at the addresses that
  registers &B8 to &BB choose. The Multiface has its ROM, its RAM and the ports of its three versions.
- **NMIs.** From the case's two buttons (`NMI Button`, `Drive Button`) and register &02; without the stack too (register
  &C0 bit 3).
- **Interrupts.** The ULA's, one at any line, and four timers' (ports &183B to &1B3B); as a pulse, or with a vector for
  each (register &C0).
- **Sound.** Three AYs or YMs on ports &FFFD and &BFFD, in stereo or mono; four DACs on the ports of the Soundrive,
  the Covoxes and the SpecDrum; the beeper.
- **Controls.** The 58 keys, two joysticks (Sinclair, cursor, Kempston, Mega Drive pads), the Kempston mouse.

The machine answers as an emulator (register &00 is &08) with core 3.02.04.

## 4. `.nex` programs

A program goes in slot `program`. The machine then starts again at 28 MHz, lets the ROM set up BASIC's variables for 40
frames, and does what NextZXOS's loader does: palettes, loading screen, banks, stack, and a jump to the program. The
reset button starts the program again.

The registers are set as `.nexload` (its source is on the official card) sets them: the layers, windows, palettes and
scrolling at their beginnings, black where no layer has a dot (&4A), the attributes black. The format is as the SpecNext
wiki describes it. Vitrine's own choice: IY at BASIC's variables, and those variables kept if the program's bank 5 has only zeros
there (a program made for the CSpect emulator does, and then uses the ROM). A file cut short before one of its banks is
refused.

**Its files.** The program is put on a small SD card of its own (`program_card.cpp`); a zip's files all come with it, in
their folders, and the `.nex` nearest to the root starts. That card is in the socket while the program is. The program's
calls to NextZXOS for files (RST 8 with a number from &85 to &B1 after it) are answered by `file_calls.cpp`, as "NextZXOS
and esxDOS APIs" on the official card describes them: opening, reading, writing, folders, the map of a file's blocks
and their streaming. What the program writes stays on that card, and can be saved as its image. A call takes about as long as
NextZXOS's. Not answered: dot commands, tapes, drivers, and of +3DOS's calls (M_P3DOS) all but IDE_BANK. There is no
clock (M_GETDATE says so), F_CHMOD changes nothing, and F_GETFREE always says 32 MB.

A `.nex` in a folder brings the folder with it, unless there is another `.nex` beside it (a collection) or more than 256 MB.

## 5. The SD card, NextZXOS and the firmware

A card's image (`.img`, with one FAT32 partition) goes in slot `sd`. It stays in its file: what the machine writes is
kept beside it, as for a hard disk, and goes into the image only when the user asks.

- **`start` = fast.** The machine takes its ROMs from the card, from `machines/next`: `enNextZX.rom` (64K, the four ROMs) and
  `enNxtmmc.rom` (8K, divMMC's), and if they are there `enNextMf.rom` (the Multiface's) and `enAltZX.rom`. So the ROMs always
  fit the card's system. The registers are set as the firmware sets them. A card without the first two files leaves the
  48K's BASIC running, with the card in its socket.
- **`start` = full.** The FPGA's own boot ROM (`specnext.boot`) reads `TBBLUE.FW` from the card, and that puts the ROMs in the
  memory itself, as in the real machine. The only dump at hand is the release candidate of 3.02.04.
- **Without a card**, and under a `.nex` program from slot `program`, the ROM is the 48K Spectrum's (`specnext.rom48`), which comes
  with Vitrine.
  Vitrine says so a moment after such a start (`MediaSlot::needed`, shown by the GUI and by `vitrine-cli run`), since the
  screen alone looks like a Next that works. A real Next without a card stops with an error.

A card put in while NextZXOS runs doesn't start the machine again.

The card's image is not firmware, so no core declares it; but the machine is not a Next without it. It is a line in
`tests/media/system-media.txt`, so `scripts/pack-firmware.ps1` puts it in `dist/vitrine-firmware.zip` under
`system-media/specnext/`, and `package.ps1 -Output` in `build/output/userdata/firmware/system-media/specnext/`: insert
it in the `sd` slot.

NextZXOS's ROMs are Amstrad's and Sky's, and the distribution may only be passed on whole, so nothing of it comes with
Vitrine.

## 6. Software to try, and its terms

Kept in `tests/data/local/specnext`, never committed. All came from public pages on 2026-12-24.

| File | From | Terms |
|---|---|---|
| `nex/pasta80-tetris.nex` | github.com/mikedailly/Pasta80_Tetris | MIT, as GitHub shows it |
| `nex/next-kong-part1.nex`, `nex/next-kong-rainbow.nex` | github.com/jonas-winkler/next-kong | MIT, as GitHub shows it |
| `nex/golem-next-1.5.0.zip` | github.com/malandante/golem-next | MIT, as GitHub shows it |
| `nex/RedPlanet_Next_v1.0.0_EN.zip` | github.com/salvakantero/RedPlanet_Next_EN | GPL-3.0, as GitHub shows it |
| `sd/sn-emulator-26.11a.zip`: System/Next 26.11a, a card's image of 1 GB with `enNextZX.rom` and `enNxtmmc.rom` | specnext.com/latestdistro | The Next License: exact copies of the whole may be passed on free of charge, never sold; each part's own licence goes first; the ROMs are Amstrad's and Sky's, for emulators by their permission |

## 7. Not done

- **The second SD socket, and the flash memory** behind port &E7: nothing answers, so a core can't be updated.
- **The clock chip, the UARTs (WiFi and the Pi), the expansion bus**: nothing answers there.
- **Contention** at 3.5 MHz is for memory only, not for ports.
- **The tape**: no input.
- **The AY's left and right mutes** (bits 6 and 5 with the chip's number) do nothing.
- **Writes to Layer 2's memory** show from the next stretch of the picture that is drawn, not to the pixel.

## 8. References

- MAME `src/mame/sinclair/next/` and `screen_ula.cpp` (BSD-3-Clause, Andrei I. Holub), ported:
  [what comes from which file](../src/cores/specnext/README.md).
- The SpecNext wiki: the `.nex` format.

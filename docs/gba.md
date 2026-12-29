<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Boy Advance

Core `gba`, in `src/cores/gba/`: Nintendo's handheld of March 2001 and the three that followed it.

| Model | What is different |
|---|---|
| `gba` | the first, with a dark panel and no light of its own |
| `sp` | the Game Boy Advance SP of 2003, folding, lit from the front. Here the same dark colours |
| `sp_bright` | the SP of 2005 (AGS-101), whose panel is lit from behind |
| `micro` | the Game Boy Micro of 2005 |

They run programs alike. Only the panel's colours differ, and "Colours as on the panel" turns that off.

## The machine

| Part | Where |
|---|---|
| ARM7TDMI at 16.78 MHz, 32K and 256K of RAM, the picture, sound, timers, transfers and interrupts | NanoBoyAdvance, `nanoboyadvance/` (its README says what was changed) |
| What a cartridge has besides its ROM | `cartridge.cpp` |
| Seiko's S-3511 clock | `devices/rtc/s3511` |
| The debugger's list of instructions, ARM and Thumb | `devices/cpu/arm/thumb.h` |

A frame is 280896 clocks, 59.73 in a second. The frame that the core counts begins at the first line of the picture's pause.

**The BIOS.** Nintendo's, or the free one by DenSinH and fleroviux, which comes with Vitrine, so the console runs without anything of the user's. With
Nintendo's in the firmware folder it takes that. "Start-up" off begins the cartridge at once, with the
registers as Nintendo's BIOS leaves them.

**Cartridges.** The header doesn't say what is on the board. Nintendo's libraries leave their names in the ROM (`SRAM_V`, `EEPROM_V`, `FLASH_V`, `FLASH512_V`,
`FLASH1M_V`, `SIIRTC_V`), and the first letter of the game's code tells the sensors: K for tilt, R and V for the gyroscope and the motor, U for the light
sensor, F for the Famicom Mini games, which look for a second copy of their ROM. A program that names no library has no save.

**Sensors.** Tilt and turning are an axis each (the right stick), or I, J, K and L. The sun gets weaker and stronger with O and P.

## Checked

- `tests/roms/gba`: our own cartridge. It tries both RAMs, the picture's RAM, ARM and Thumb code, five of the BIOS's routines, a timed transfer, three kinds
  of interrupt, battery RAM, all six voices and the ten buttons.
- Julian Smolka's gba-tests: ARM, Thumb, memory, saves and the BIOS all pass, the last with Nintendo's BIOS.
- NanoBoyAdvance's own tests (hw-test): nearly all as on the console. Not so: transfers that count down across 128K of ROM, a transfer that breaks into a
  burst from the ROM, one of six of the sleeping processor's times and one of seven exact times of the picture, each by a clock or two.
- alyosha's tests, 138 programs each measured on a console: 71 write that all is well. The others mostly look at single clocks: an interrupt or a transfer in an
  instruction's own time, the user registers straight after `LDM ^`, the prefetch's rarer turns, the serial port.
- Twenty-eight cartridges, each played for a minute, among them *Doom*, *Metroid: Zero Mission*, *Mother 3*, *Golden Sun*, *Payback*, *Boktai 2* with its clock and light
  sensor and *Koro Koro Puzzle* with its tilt sensor. All reach their game.

## Open

- The link cable, and with it a game for several players from one cartridge.
- The e-Reader and its cards, the Game Boy Player with its motor, the video cartridges' larger ROMs.
- The motor of *Drill Dozer* and *WarioWare: Twisted!* turns nothing.
- The console plays Game Boy cartridges too, in another chip. For those there is the Game Boy core.
- The tests' failures above.

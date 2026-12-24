# COMX-35

Core id `comx35`: Comx World Operations' COMX-35 of Hong Kong, 1983.

## 1. Status

- **Models.** The PAL machine and the NTSC one, with BASIC V1.00 or V1.01.
- **Picture and sound.** The CDP1869 and CDP1870: 40 x 24 characters whose shapes are in RAM, a tone and noise.
- **Expansion.** The joystick card, or the box with two disk drives, a 32K RAM card and the joystick card.
- **Programs.** `.comx` files, cassettes (accelerated) and disks, which are written back.
- **Services.** Memory domains with the system bus, registers, disassembler, tracer, execution hooks, the on-screen keyboard and the
tape panel.

## 2. The hardware as emulated

- **Clocks.** The picture's crystal halved: 2.813 MHz and 312 lines (50.09 Hz) for PAL, 2.835 MHz and 262 lines for NTSC.
- **Refresh.** Every other S1 cycle asks for a DMA cycle once Q has gone up. It costs the CPU a sixth of its time, and the
  cassette's timing counts on it.
- **Memory.** 16K of BASIC, 32K of RAM, and in the video system 2K of character memory and 1K of page memory. The CPU
  reaches those only while nothing is being shown.
- **Keyboard.** A CDP1871 scans the keys and gives ASCII. EF3 says that a code is there, EF2 that the key is still down.
- **Interrupt.** At the end of the display. EF1 is the predisplay.
- **Box.** OUT 1 chooses a slot, whose card appears at C000 to DFFF, with the box's own ROM at E000.
- **Disk card.** A WD1770 with 35 tracks of 16 sectors of 128 bytes, one or two sides, FM.

MAME has 2K of page memory; the machine has 1K, as the Emma 02 emulator's description says.

## 3. Controls

The letters, digits and signs are on their own keys where a PC has them: `<` on -, `>` on ], `\` on [, `?` on `, `+` on ;,
`-` on ' and `*` on the backslash. CR is Enter, CNTL Left Ctrl, ESC Escape, DEL Backspace. The joystick by the keys is
the arrow keys. `Reset` is RT. `P1` and `P2` joysticks are on the pads when a joystick card is in.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `comx35p` | `comx35p` PAL, `comx35n` NTSC |
| `basic` | sync | V1.01 | V1.00 |
| `expansion` | sync | none | The joystick card, or the box |
| `accelerate` | sync | on | Shortens the loader's waiting loops; the memory loaded is the same |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 5. Media

The title waits for a key: press CR first.

| Slot | Files | How it starts |
|---|---|---|
| Program | `.comx`, `.hex` | `RUN` |
| Tape | `.wav`, `.csw` | `PLOAD`, Play, then `RUN` |
| Disk 1, 2 | `.img`, `.imd`, `.td0`, `.hfe` | `DOS CAT` lists it; `DOS RUN,"NAME"` |

## 6. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

The box needs both its ROM and the disk card's.

## 7. Checked with

Tests `[comx35]`: the frame rates, BASIC in both versions, program files, the pitch of `MUSIC`, a program saved to tape
and loaded in both speeds with the same memory, disks listed, loaded and written, the joysticks, states and replay, with
a disk working too.

Looked at: the title on both models; twelve games from `.comx` files (Space Invaders, Diver, Cross Bomber, Cross Fire,
Happiehap 2, T3tri5, Get Your Gadget, Raider, Tennismania, COMX Draak, Cross Horde, Maze Race); a disk's `DOS CAT` and
Space Invaders run from it. Maze Race is a disk edition whose first line is `DOS NEW`: it needs the box, or `RUN 2`. No
recording of a real COMX tape was found.

## 8. Not done

- The 80-column card, the printer cards, the thermal printer and the F&M EPROM boards.
- F&M BASIC's files (`.comx` of kind 6) load only where F&M BASIC is; it is not offered as a card.
- Data files (`.comx` of kind 5) are refused: a program reads them itself from tape.

## 9. References

- MAME `src/mame/comx/comx35.cpp`, `src/devices/bus/comx35`, `src/devices/sound/cdp1869.cpp`,
  `src/devices/machine/cdp1871.cpp` and `src/lib/formats/comx35_dsk.cpp` (BSD-3-Clause, Curt Coder). No code was taken.
- RCA's CDP1869C, CDP1870C and CDP1871 datasheets.
- The Emma 02 emulator's machine descriptions, for facts about the memory and the box. Its source was not read.

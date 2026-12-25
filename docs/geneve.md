<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Myarc Geneve 9640 (`geneve`)

## 1. Status

Built 2026-12-25. Both models start GeneveOS (MDOS) from a disk with every known boot ROM, and MDOS's own programs, MyBASIC,
MY-ART with the mouse, and the TI-99/4A's cartridges in its TI mode run. Hard disks and memory cards aren't there: see section 8.

## 2. Models

| Model | What it is |
|---|---|
| Geneve 9640 (`geneve`) | Myarc, 1987: a computer on a card for the TI-99/4A's expansion box, which takes the console's place |
| Geneve 9640 with GenMod (`genmod`) | The same board changed by its owner so that a memory card fills the whole 2M space |

## 3. The machine

- **Processor**: a TMS9995 at 12 MHz (3 million cycles a second), with 256 bytes of memory of its own.
- **Memory**: 512K with one wait state; 32K or 64K of fast memory without; 16K of boot ROM. Myarc's gate array maps the
  processor's 64K onto 2M by eight registers of 8K pages. The expansion box is at the pages B8 to BF.
- **Picture**: a Yamaha V9938 with 128K. The board holds the processor for 14 cycles after an access to it, unless a program
  turns that off.
- **Sound**: an SN76496, and TI's Speech Synthesizer on a card (`speech`).
- **Keyboard**: a PC XT's, by scan codes: 83 or 101 keys. Two joysticks; a mouse on the video chip.
- **Clock**: an MM58274, which starts at the time of the setting `clock`, so that a recording can be repeated.
- **TI mode**: the gate array then has the devices where the TI-99/4A has them, plays the part of its GROMs with 64K of the main
  memory, and that of a cartridge with two pages more.

| Sync setting | Default | |
|---|---|---|
| `model` | `geneve` | or `genmod` |
| `boot_rom`, `genmod_rom` | `1.00` | also 0.98 (Geneve only) and 2.00 |
| `fast_ram` | on | the second 32K of fast memory. MDOS from version 2.5 on stays at "Loading MDOS" without it |
| `turbo`, `ti_memory` | on, off | the GenMod's two switches |
| `disk_card` | `Myarc` | `CorComp` (double density) or `TI` (single density) |
| `speech` | on | the speech card, for programs in TI mode |
| `keyboard` | `101` | or `83` |
| `clock` | `1988-06-01 12:00:00` | |

## 4. Disks

Four drives (three with TI's card) take the TI-99/4A's sector images (`.dsk`, 256-byte sectors) up to 80 tracks and 36 sectors,
and PC99's track images. The boot ROM looks for the system by itself:

| Boot ROM | The system's file on the disk |
|---|---|
| 0.98, 1.00 | `SYSTEM/SYS` |
| 2.00 | `SYSTEM-SYS` |

`AUTOEXEC` is a text file of MDOS commands that runs at the start. The disk's directory is listed with `DIR`, a program started by
its name, a file copied with `COPY A:NAME B:`.

**TI-99/4A programs.** `TIMODE` in AUTOEXEC loads what the mode needs, and then `GPL` opens the TI-99/4A's title, or `GPL PARSEC`
starts a cartridge saved as a file of that name.

## 5. Firmware

See [firmware.md](firmware.md). The boot ROM 1.00 and the Myarc card's ROM are needed; the others only for the setting that names
them. None may be shipped.

## 6. Checked with

- GeneveOS 6.50 with the ROMs 0.98 and 1.00, 6.70 from an 80-track disk, and both ROMs 2.00 with the system's file renamed.
- `DIR`, `DIR/W`, `TIME`, and `COPY` to a second drive, whose image then holds the file.
- MyBASIC 3.00; MY-ART in 256 colours, whose pointer follows the mouse.
- In TI mode: TI BASIC, Parsec (joystick, and louder by a clear margin with the speech card, which has not been listened to), Munch
  Man and Pole Position.
- Our own test ROM (`tests/roms/geneve`): the mapper, all of the memory, loops in each kind of it, the three timers, the clock, the
  GROM simulator, the disk card, the sound, 256 colours, every key, the joysticks and the mouse's buttons.

It runs at about eight times the real speed.

## 7. Found on the way

- The TI-99/4A core's "CorComp" card had been given the Myarc DDCC-1's ROM, and worked with neither. They are two cards now
  ([ti99.md](ti99.md)).
- The Myarc card has its registers at odd addresses. The TI-99/4A's sixteen-bit read has to touch the odd byte too, or the
  controller's data request never goes away.

## 8. Not done

- Myarc's HFDC and SCSI cards, so no hard disks; the Horizon RAM disk; the PFM (a boot ROM that can be rewritten); the Memex card on
  an unchanged Geneve.
- The SNUG BwG card: no boot ROM known here drives it.
- MDOS's single step.
- `DEL` and `FORMAT` were not confirmed.
- The left button of the mouse draws nothing in MY-ART that could be seen, while the right one hides the palette.

## 9. References

- MAME `src/mame/myarc/geneve.cpp`, `src/devices/bus/ti99/internal/genboard.cpp` (LGPL-2.1-or-later, Michael Zapf): the board and
  the gate array were ported from these; `THIRD-PARTY-NOTICES.md`.
- Ninerpedia: [wait states](https://ninerpedia.org/wiki/Geneve_wait_state_generation),
  [CRU](https://ninerpedia.org/wiki/Geneve_CRU_definitions), [memory map](https://ninerpedia.org/wiki/Geneve_logical_memory_map).
- [WHTech's Geneve archive](https://ftp.whtech.com/Geneve/): the systems, programs and manuals.
- National Semiconductor, *MM58274C*; Texas Instruments, *TMS9995* and *TMS9901* data manuals; Yamaha, *V9938 Technical Data Book*.

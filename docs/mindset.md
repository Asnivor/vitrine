# Mindset

Core id `mindset`: the graphics computer of Mindset Corporation, 1984, with a coprocessor that moves blocks of pixels as
the Amiga's would a year later. It runs MS-DOS and part of IBM's software.

## 1. Status

Works: the machine's own MS-DOS 2.11, Vyper, Odesta's chess and PC Paintbrush start from their disks. About five times real
time. Bitsavers has more to try: Lumena, Designer, 4-Point Graphics, GW-BASIC, Caddraft, Volkswriter and the video programs.

## 2. The hardware as emulated

One model: 256K of RAM and two drives.

- **Processor.** 80186 at 6 MHz with its own interrupt controller, timers and DMA.
- **A PC's ports.** 0000h to 7FFFh are only watched. Each access is noted, a DMA channel takes the note to memory, and an
  interrupt has the BIOS do what a PC's hardware would have.
- **Picture.** 16,000 or 32,000 bytes of 32K of video memory, in sixteen of 512 colours: 320 by 200 in 2, 4 or 16 colours,
  640 by 200 in 2 or 4, 320 or 640 by 400 interlaced. A television's raster at 59.94 Hz. An interrupt comes at the line a
  program chooses.
- **Coprocessor.** Copies, fills, lines, polygons and text with masks, shifts, transparency and the sixteen ways to
  combine. Its result is there at once, and it says that it is done after four clocks for each memory access, which is an
  estimate.
- **Sound.** An 8042 with its own program and converter; the stereo module adds the other channel.
- **Keyboard and mouse.** An 8749 in the keyboard, and an 8042 it talks to. Both run their real programs. A mouse and a
  joystick go into the same place.
- **Disks.** A uPD765 with two 5.25-inch drives of 360K.

## 3. Firmware

All local only: no permission to redistribute has been found. All five files are needed: the BIOS's two halves, the
system's and the sound's 8042 and the keyboard's 8749. See [firmware.md](firmware.md).

## 4. Controls

"Key ..." buttons carry the keyboard's legends. F1 to F12 on the host are Vitrine's own, so the Mindset's F1 to F10 have left
Alt with 1 to 0, and Start, Pause, Sys Config, Reset, Break and End have left Alt with S, P, C, R, B and E.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `stereo_module` | sync | on | In the first expansion slot |
| `volume` | cosmetic | 75 | |

## 6. Media

Drives A and B take 360K disks as `.img`, `.imd`, `.td0`, `.scp`, `.hfe`, `.mfm` and the other PC disk formats. A disk with a
system starts by itself, once the settings are left.

The settings screen comes first at every start, since nothing keeps what is set there. Alt and Reset together leave it.
Vitrine types them when it loads a disk itself.

## 7. Checked with

The BIOS (1.07): settings, diagnostics and the turning logo, with sound. **Vyper**: title, and the game with its panel, from
`.imd` and `.scp`. After "PRESS ANY KEY" the title stays for about a minute, while the game reads one sector in each turn of
the disk.

Our own test ROM (`tests/roms/mindset`) tests RAM, the video memory, each picture mode, the coprocessor, the
mailboxes, both sound channels, the record of a PC's ports and every key, with programs of ours for the controllers
too.

## 8. Not done

- **Cartridges**: Bitsavers has a dump of the video titler's and of the hard disk's, neither tried.
- **The serial, printer and modem modules**, and smaller memories.
- **Coprocessor:** copies from right to left, and the report of collisions.
- **Pictures from outside** (the video input that titles are laid over).

## 9. References

- MAME `src/mame/mindset/mindset.cpp` (BSD-3-Clause): the ports, the watched range, the display, the coprocessor and the
  microcontrollers' wiring. Ported; see [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md).

# Agat

Core id `agat`: the first personal computer the Soviet Union made in numbers, a 6502 machine that takes after the Apple II
without being one.

## 1. Status

Written and run 2026-12-23 (§8 has the software tried):
- **Models.** Agat-7 (1984) and Agat-9 (1986).
- **Picture.** Each model's own text and graphics modes and the Agat-9's palettes and Apple II modes; 592 x 288 with the
  border, 50.08 Hz.
- **Disks.** 840K drives on the Soviet controller and 140K drives on a Disk II type one, two of each.
- **Keyboard**, paddles or joysticks, speaker, cassette (recording and accelerated loading).
- **Memory cards.** The Agat-7's 32K card and language card; up to three of the Agat-9's 128K cards.
- **Services.** Memory domains, registers, 6502 disassembler, tracer and hooks, on-screen keyboard, media slots, disk
  information, drive lights.

Not there: the printer card, the keys К1 to К9 (no source says what they send), and the Agat-7's rarer larger main boards.

## 2. The hardware as emulated

- **Clocks.** The 6502 runs at 14.3 MHz / 14 and the dots at 10.5 MHz, from two crystals. 672 dots, 312 lines.
- **Text.** The Agat-9's cells are seven dots wide: its timing PROM (D61) gives a text line 48 cells of 14 dots and a graphics
  line 42 of 16, and its character PROM leaves the eighth column empty. The Agat-7's are taken as eight.
- **Colours.** Red, green and blue, and a bit that halves the light.
- **Interrupts,** when on: an NMI once a frame and an IRQ every 32 lines (Agat-7) or eight (Agat-9). When in the frame the
  Agat-9's come is read from its PROMs and not yet confirmed with a program.
- **Agat-7 memory.** 32K, a 16K window at &8000 onto the 32K card in slot 4 or 6, and a language card in slot 2 that is read
  or written but never both.
- **Agat-9 memory.** Eight windows of 8K, each onto one of sixteen banks or a card's; the last two share their addresses with
  the monitor. A write to &C0F0 makes it an Apple II: windows 6 and 7 are then its ROM, 14 and 15 its language card, until
  the power goes off.
- **Slots.** The 840K controller is in slot 5. The 140K one is in slot 3 of the Agat-7 and slot 6 of the Agat-9, each with its
  own boot ROM.
- **140K controller.** The Disk II's behaviour without its sequencer PROM. The Agat's card has PROMs of its own; dumps exist
  and are not decoded.

## 3. Starting a disk

Both monitors try the 840K drive first and wait there for a disk. An 840K disk so starts by itself. For a 140K disk press
Reset for the monitor's `*` and type `C300G` (Agat-7) or `C600G` (Agat-9), or set `drives` to 140K only. Vitrine's typed
loading does the first.

A tape loads from the Agat-7's monitor with `from.toR`, as `800.8FFR`, then Play; `from.toW` saves. The Agat-9's monitor has
no commands for tapes: its `W` is gone and its `R` lists memory. Its routine at &FF07 is there for programs, and reads the
Agat-7's tapes.

## 4. Firmware

All local only. The ids and SHA-1s are in [firmware.md](firmware.md): a monitor, a character ROM and a 140K boot ROM for each
model, and the 840K boot ROM they share. The Agat-9's second monitor is optional.

## 5. Media

| Slot | Files | |
|---|---|---|
| Disk 1, 2 | `.dsk`, `.aim`, `.nib`, `.im` of 840K; `.dsk`, `.do`, `.po`, `.nib`, `.woz` of 140K | The size says which drive it goes in |
| Tape | `.wav`, `.csw` | |

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `agat7` | |
| `drives` | sync | both | 840K and 140K, or one kind only |
| `memory` | sync | 128 | The Agat-9's: 128, 256, 384 or 512K |
| `card` | sync | 4 | The slot of the Agat-7's 32K card |
| `monitor` | sync | 9 | The Agat-9's ROM |
| `accelerate` | sync | on | Shortens the monitor's waiting loop |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 7. Controls

On the host: РЕД is Esc, СБР Pause (it resets with УПР, Ctrl), РУС left Alt, ЛАТ CapsLock, ПВТ (repeat) right Alt. The rest are
the keys with the same Latin letters.

Port &C063's bit 7 is set while the keyboard is in ЛАТ; the Agat-9's monitor turns letters into Cyrillic by it.

## 8. Compatibility

- **Agat-9, 840K.** ИКП's colour menu, РАПИРА-АГАТ 1.3, Super DOS by Dvijer, "Агат-Apple" and the menus of nine game
  collections. From one of them Swashbuckler plays in the Apple II mode, with its title picture.
- **Agat-7, 140K.** All eleven system disks run (Школьница, AGAWT, ALV's DOS and graphics, an assembler, ИКП, SCHM, SYS7,
  a toolkit, a memory test, a word processor). A game collection by Biss answers "access closed": the copy lacks its protection.
- **840K disks and the models.** Of 209 different ones tried on both models, well over a hundred run properly only on the Agat-9
  and a handful only on the Agat-7. The game shelf starts an 840K disk on the Agat-9 unless its name or folder says Agat-7.
- **Protected disks.** Two makers of collections marked their disks in the address fields: Serge's have the sector's number in
  place of the volume's, the Volzhsky ones another end byte, two bytes of their own after each data field's end, and on the
  first track a single field of 5,052 bytes (header `FE 5A AA AA`) that runs through where sectors 2 to 19 would be. `.nib` and
  `.aim` files keep that. A `.dsk` can't, so
  `aplgams1.dsk` and its like stop at the start, on blue stripes.
- **The 32K card in slot 4.** Karateka (`KAR_KN.DSK`), `BLACKBLT.DSK`, ИКП's 140K editions (M033V2, M040V2) and a word
  processor look for it there. With the card in slot 6, ИКП shows stripes and Karateka crashes.
- **Don't run.** `BABA_YGA.DSK` and `eim.dsk` stop in the monitor. Groom starts with its own operating system and can't read
  its dialogue file.

## 9. Sources

The Agat-9's technical description, the controllers' manuals and the PROM dumps from agatcomp.ru; MAME's Agat drivers
(BSD-3-Clause), as behaviour.

## Open items

In the issue tracker, under [`core: agat`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+agat%22).

# Juku

Core id `juku`: Estonia's school computer, designed by the EKTA bureau in Tallinn and made in number by the Baltijets works
in Narva from 1988.

## 1. Status

Written and first run 2026-12-24. BASIC and EKDOS with its programs run on the E5104. No machine was at hand to compare
with.

- **Models.** The E5104 of Baltijets and the first, the E5101, with any of seven monitors.
- **Picture.** 320 x 240 dots, or whatever a program makes of the two timers.
- **BASIC.** JBASIC's cartridge.
- **Mouse.** The E4701 made for it.
- **Disks.** Two drives, with EKDOS and CP/M.
- **Services.** Memory domains, registers, 8080 disassembler, tracer and hooks, on-screen keyboard, drive light.

## 2. The machines

| `model` | Monitor (`monitor`) | |
|---|---|---|
| `e5104` | `3.43m-37` | The one made in number |
| `e5101` | `2.43-32` | The first |

Both have 64K of RAM and the same case. Any monitor can be chosen for either. `3.3` has a BASIC of its own and doesn't work
with the cartridge.

## 3. The hardware as emulated

- **CPU.** A KR580VM80A (8080A) at 2 MHz.
- **Memory.** Port C of the first PPI chooses one of four maps: the ROM at &0000; its last 10K at &D800; the same with the
  cartridge at &4000; RAM alone. Writes always reach the RAM, whose last 10K are the picture.
- **Picture.** Two 8253s (&10, &14) make its times in characters of 1 us and in lines. As the ROM sets them: 64 us and 313
  lines, 49.92 Hz.
- **Third 8253 (&18).** The serial port's clock, the speaker and a count of frames. Port A's bit 4 makes the speaker
  louder.
- **Interrupts (&00).** An 8259: serial (2, 3), frame (5) and mouse (6).
- **Keyboard.** A decoder chooses one of 16 columns, and an encoder gives the number of the key in it.
- **Mouse (&80).** An interrupt for each step or button; the port says which.
- **Disks (&1C).** A KR1818VG93 (WD1793). Its data register stops the CPU until the byte is there. The monitor chooses the
  controller: nos. 24 and 3.3 turn every byte over, as for a 1791 or 1792, and nos. 32 and 43 look for it on a card, at &30
  to &33 with a latch at &34. No document of that card was found: it follows the monitor's code.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons carry the keyboard's legends. On the host: F1 to F8 are on the numeric keypad, because the F-keys are
Vitrine's own; ERASE is Insert, `[` and `]` PageUp and PageDown. `Mouse X`, `Mouse Y`, `Mouse Left` and `Mouse Right` are
the mouse. Then `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `e5104` | |
| `monitor` | sync | by model | Seven ROMs |
| `basic` | sync | on | JBASIC's cartridge: `A` at the monitor's prompt |
| `volume` | cosmetic | 50 | |

## 7. Media

| Slot | Files |
|---|---|
| Drives 1 and 2 | `.juk` (the sectors alone, 819200 bytes), `.imd`, `.td0`, `.hfe`, `.scp` |

- `T`, `D`, `D` at the monitor's prompt starts a disk.
- A disk has 80 tracks on two sides, ten sectors of 512 bytes. A `.juk` has a cylinder's two sides together, but CP/M uses
  all of side 0 and then side 1: two tracks reserved, blocks of 4K, 128 names, and every other sector first. The media tool
  lists the files.

## 8. Checked with

- **BASIC** calculates on both models.
- **EKDOS 2.29 and 2.30** start on the E5104 and list their files. Arkanoid, Robbo, Boulder and Indiana Jones run, the last
  with sound; Tetris and Xonix reach their menus. Digger stops for want of a RAM disk.
- **The other monitors:** no. 31 starts EKDOS; no. 24 is for another keyboard; 3.3 runs its own BASIC with the cartridge
  out, and with it in prints `?14` without end; no. 43 is for a PC's keyboard, which isn't emulated.
- The layout of the disks was checked with a script on the nine images here: with the sides one after the other, programs
  begin where the directory says.


Tests: `[juku]` (`src/cores/juku/tests/`). Those marked "(local)" need the firmware. `tests/roms/juku` is our own
test ROM, which needs none.

## 9. Not done

- **Cassettes.** The ROM no. 32 has routines for them, but no image was found and no document says how the interface is
  wired, so there is no tape slot.
- **The RAM disk** that Digger stops for the want of: open.
- **Single-sided disks** of 409600 bytes: none was found to try.
- **The school's network** on the serial port, and the printer: nothing is on either.

## 10. References

- MAME `src/mame/ussr/juku.cpp` and `jukumouse.cpp` (BSD-3-Clause, Dirk Best and Märt Põder): the wiring, keyboard, mouse
  and firmware set. No code was taken.
- Märt Põder's collection of the Juku's documents and ROMs (github.com/infoaed/juku3000).

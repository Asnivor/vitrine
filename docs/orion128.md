# Orion-128

Core id `orion128`: the computer V. Sugonyako, V. Safronov and K. Konenkov published for home builders in the magazine
Radio in 1990, with the Z80 Card II and the Orion-Pro.

## 1. Status

Built (2026-12-22):
- **Models.** Orion-128 (8080), Orion-128 with the Z80 Card II, and Orion-Pro, with fifteen ROM sets.
- **Picture.** 384 x 256 dots at 10 MHz in a 64 us line, 312 lines, 50.08 Hz, with the border a television shows (521 x
  288). Two, four or sixteen colours; 480 dots on the Z80 card, 512 and bit planes on the Orion-Pro.
- **Keyboard.** The Radio-86RK's or the MS 7007, as the ROM wants, with Latin and Cyrillic legends.
- **Sound.** The speaker, an AY-3-8910, and optionally the cassette output.
- **ROM disk** with ORDOS, up to 1M.
- **Tape.** `.rko` files as the monitor's own signal, WAV and CSW; recording. Loads are accelerated by default, with the
  memory the same as in real time.
- **Programs straight into memory** (not on the Orion-Pro).
- **Disks.** Two drives, `.odi` images, reading and writing.
- **Services.** Memory domains, registers, 8080 and Z80 disassemblers, tracer and hooks, on-screen keyboard, media slots,
  drive lights.

## 2. The machines

| `model` | Year | CPU | RAM | ROM sets (the first is the default) |
|---|---|---|---|---|
| `orion-128` | 1990 | 8080, 2.5 MHz | 128 to 512K (256K) | Monitor 2; 2.2; 2 for the MS 7007 |
| `z80-card-2` | early 1990s | Z80, 2.5, 3.5 or 5 MHz (3.5) | 128 to 512K (512K) | 3.4, 3.5, 3.3, 3.2, 3.1, Peterburg 1991; 3.5, 3.4 and 3.2 for the MS 7007 |
| `orion-pro` | 1994 | Z80, 5 MHz | 512K | BIOS 2.10, 2.00, 1.00 |

## 3. The hardware as emulated

- **Memory.** Pages of 60K at &0000, chosen at &F900. &F000 to &F3FF is always page 0's. The monitor's 2K of ROM is at
  &F800; after a reset it answers at every address until the CPU jumps into it.
- **Ports are memory** on the 8080: the keyboard's PPI at &F400, the ROM disk's at &F500, the user's at &F600, the disk
  controller at &F700, and behind the ROM the latches: the picture's mode at &F800, the RAM page at &F900, the picture's
  place at &FA00. `IN` and `OUT` reach the address whose two halves are the port's number.
- **No waits.** Neither MAME nor Emu80 slows the CPU for the picture, and no description that says otherwise was found.
- **Picture.** A column of 256 bytes to eight dots. The second plane is the same address in RAM page 1. Modes: 0 green on
  black, 1 yellow on cyan, 2 and 3 off, 4 black, red, green and blue, 5 cyan, white, yellow and magenta, 6 and 7 an ink and
  a paper of sixteen for each eight dots. MAME gives modes 1 and 5 other colours; Emu80's are used.
- **Sound.** The 8080's interrupt-enable output is the speaker, so `EI` and `DI` make the sound. The Z80 card has a latch at
  &FE (bit 4) and a flip-flop at &FF.
- **AY-3-8910.** Registers are chosen at &F73F and written at &F73E, or at ports of those low bytes on the Orion-Pro, as V.
  Pushkov's test program of 2000 documents in its source. The Z80 card also answers at the ZX Spectrum's ports, as in
  Emu80. The 1.75 MHz clock is Emu80's.
- **Z80 Card II.** &FB00 (also port &FB) chooses a 16K segment for &0000, RAM in place of everything at &F000, and the
  interrupt at the end of each picture, which is held until it is taken.
- **Orion-Pro.** Three 16K windows, two ROMs, the RAM page and the Orion-128 mode at ports 4 to &0A; the PPIs at &18 and
  &28, the disk controller at &10. Bit 5 of port &0A runs the Z80 at 2.5 MHz, from the same source as the AY.
- **Disk controller.** A WD1793 with two double-sided drives of 80 tracks and five sectors of 1024 bytes. The drive and
  side latch answers at &F714 and &F720, and a second board's at &F708.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md); Monitor 2 is required, the others are needed when their set is chosen. ROM disks are media: the
machine starts without one, in its monitor.

The monitors differ in how they start the ROM disk:

| Monitor | At power-on |
|---|---|
| 2, 3.1, 3.2, 3.4, Peterburg, and the MS 7007 ones | Starts the ROM disk's ORDOS |
| 2.2 | Shows its prompt `=>`. Type `R` and Enter for the ROM disk |
| 3.3, 3.5 | Starts the system on the disk in drive A, and shows its prompt without one. They have no command for the ROM disk |

The machine "Orion-128 with a Z80 card, starting from disk" is the one with monitor 3.5. The game shelf chooses it for a disk
with OS-DOS 3 or ACP/M.

## 5. Controls

"Key ..." buttons carry the keyboard's legends. On the host: F1 to F5 are the keypad's 1 to 5, ↖ Home, СТР PageUp, АР2
PageDown, ПС End, ЗБ Backspace, ВК Enter, УС Ctrl, СС Shift, РУС/ЛАТ CapsLock or left Alt. Then the tape's six buttons,
`Reset` and `Power`. On the MS 7007 the signs are typed without the shift and the digits with it, as its ROMs have them; its
keypad's digits need none. `Reset` keeps the RAM, and so the RAM disks.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `orion-128` | |
| `monitor` | sync | by model | The ROM, and with it the keyboard |
| `memory` | sync | by model | 128, 256 or 512K |
| `speed` | sync | 3.5, Orion-Pro 5 | The Z80's clock in MHz |
| `ay` | sync | on | The AY sound chip |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `ay_volume`, `tape_volume` | cosmetic | 50, 75, 0 | |

## 7. Media

| Slot | Files | |
|---|---|---|
| ROM disk | `.bin`, `.rom` | ORDOS and its programs. Put it in first |
| Tape | `.rko`, `.rk`, `.wav`, `.csw` | |
| Drive A, B | `.odi` | 819,200 bytes |
| Program | `.rko`, `.bru`, `.ord`, `.ori` | Goes into memory once ORDOS is up, and is run |

**From tape,** with the ROM disk that has CH4: choose `CH4¤` in the shell and press Enter. Press `A`, which reads at the
tape's own speed, then Play. When it stops, any key shows the file; F4 leaves. The program is now in drive B: move there
with the right arrow and press Enter. (Enter in CH4 reads at the monitor's fixed speed, and wants the tape running first.
At 3.5 MHz only `A` works, as the constant is made for 2.5.)

**From disk,** with the same ROM disk: `ALT33¤` lists a disk of ORDOS files, and Enter copies one to drive B. Wait for the
copy to end, press Reset and start it from there. `DOS¤` and `BOOT¤` start the system on a disk that has one.

**From a system disk,** without a ROM disk: monitors 3.3 and 3.5 start OS-DOS 3 (60K) and ACP/M, and with them the disk's
commander. OS-DOS 2 (48K) comes to its prompt there too, but shows nothing: it runs in memory page 1 and prints through the
monitor, which then draws in that page, while the picture is always page 0's. It wants `DOS¤`.

## 8. Checked with

| Program | From | Result |
|---|---|---|
| Xonix | tape, real time and accelerated, 8080 and Z80; program | The same bytes each way; plays |
| Zoo, Treasure (Sokrovishche) | disk 'games', through ALT33 | Play |
| Tutankhamun, Digger, Tetris, Pingvin, Zoo | program | Play; Tutankhamun's sound recorded, of the right length |
| All 82 `.rko` files | program | Nearly all show their title, menu or first question; looked at as pictures, most not played |
| All 114 `.odi` files of the list | ALT33 | 59 list their ORDOS files. 55 show an empty list; the eight of these looked into are CP/M disks |
| OS-DOS48 2.3 and 2.41 (`disk1`, `disk4`) | disk, DOS and BOOT | Reach their prompt; `DIR` lists. On the Z80 card the keyboard runs one key behind there: DOS looks for a break as soon as it has shown a key, finds it still down, and waits in the ROM for the next. Press Enter twice |
| `game1715`, `rebus` | disk, DOS | CP/M starts its commander, on both CPUs |
| `osdos370`, `cpm370` | disk, DOS, Z80 card | Start their commander or Bridge Panels; on the 8080 they stop, as Z80 systems |
| All 114 `.odi` files | disk, Z80 card with monitor 3.5 | 62 start: ACP/M and OS-DOS 3 with Bridge Panels, another commander or their prompt, and AltDOS asks for the time. `games10`, `games13`, `disk24` of error404 and `altdos`, which `DOS¤` and `BOOT¤` can't start, are among them. The others are OS-DOS 2 and disks of files |
| `sexshop` | disk, Orion-Pro's loader | OS-DOS48 starts |
| AYTST 1.10 | program, 8080; Z80 with its type byte set | Finds the AY, tests three channels and an effect |
| Orion-Pro BIOS | ROM | Menu, monitor, CP/M from ROM, Orion-128 mode with the ROM disk, tests |

AYTST takes the Z80 card for an Orion-Pro unless the byte at its fourth address is 0, which its text describes.

Tests: `[orion128]` (`src/cores/orion128/tests/`), all with the firmware: every ROM set boots and types, processor speeds,
colour modes, tapes in both speeds, a game, the AY, disks booted and written, states and replay for every model.

## 9. Open items

In the issue tracker, under [`core: orion128`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+orion128%22).

## 10. References

- The articles in Radio 1990, numbers 1 to 4, and after: the circuit, the monitor and ORDOS.
- MAME `src/mame/ussr/orion.cpp`, `orion.h`, `orion_m.cpp`, `orion_v.cpp`, and `radio86.cpp` for the keyboards
  (BSD-3-Clause): the memory maps, the firmware set and the Orion-Pro. No code was taken.
- Emu80 v4 (GPL-3.0-or-later): the colours, the pager and the second disk latch. No code was taken.
- The texts on the disks and the ROM disk: VC, CH4, AYTST and COM-AY.

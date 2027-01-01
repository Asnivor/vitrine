# Compis

Core id `compis`: the computer that Sweden had made for its upper secondary schools, from TeleNova, 1985, and the Compis II
of 1986. It ran CP/M-86 under Intel's iRMX, and later MS-DOS.

## 1. Status

Works: CP/M-86 with its Swedish menu and TeleNova's MS-DOS 3.20, the three ROMs and both graphics boards. About seven times real
time.

## 2. The machines

| `model` | Year | Memory | |
|---|---|---|---|
| `compis` | 1985 | 256K (128K or 256K then) | |
| `compis2` | 1986 | 512K (256K to 768K then) | A socket for an 8087 |

| `rom` | Date |
|---|---|
| `2.0` | May 1985 |
| `3.02` | September 1986 |
| `3.03` | March 1987, the default |

ROM 2.0 is four chips and has another map than the later ones.

## 3. The hardware as emulated

- **Processor.** 80186 at 7.68 MHz, with an Intel 80130 for more interrupts and timers.
- **Picture.** A graphics board with a uPD7220 and memory that the CPU only reaches through it. HRG has 32K and 640 by 400
  dots; UHRG has 128K and 1280 by 800, interlaced: two fields of 400 lines, drawn here in one go. The raster follows the number of lines the chip was given. One colour: green,
  amber or white.
- **Keyboard.** An 8748 with its real program, on a serial line to an 8251, bit by bit. Its loudspeaker is the machine's.
- **Clock.** An MM58174, which starts at noon on 1 January, so that runs repeat. The chip keeps no year: MS-DOS says 1987.
- **Disks.** An Intel 8272 with two 5.25-inch drives of 80 tracks, 720K.
- **Serial ports.** An Intel 8274; the Z80 DART's part of it is there. **Printer** on the 8255.
- **Cassette.** Timer 0 writes to the tape, its input and the 8255's port B bit 2 read it, and port 300h bit 0 runs the motor.
  No program that uses it has been tried.

## 4. Firmware

All local only: no permission to redistribute has been found. See [firmware.md](firmware.md). Needed: the two halves of ROM 3.03
and the keyboard's 8748. The 80130's own ROM has never been dumped; the machine's ROMs don't use it.

## 5. Controls

"Key ..." buttons carry the Swedish keyboard's legends, and each letter is where it is on the host's. F1, F2 and the keys
with a sign in a frame have left Alt with 1 to 7. Avbryt is ScrollLock, Start-Stop is Pause, Sök PrintScreen.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `rom` | sync | `3.03` | |
| `memory` | sync | by model | 128K, 256K, 512K or 768K |
| `graphics` | sync | `hrg` | Or `uhrg` |
| `coprocessor` | sync | off | The 8087 |
| `monitor` | cosmetic | green | Or amber, white |
| `volume` | cosmetic | 50 | |

## 7. Media

Drives A and B take 720K disks as `.img`, `.td0`, `.mfm`, `.imd`, `.hfe`, `.scp` and the other PC disk formats. A disk with a
system starts by itself. The disks of system 2, which is CP/M-86, have no FAT directory, so the media library can't list them.

The tape slot takes WAV and CSW recordings.

## 8. Checked with

| Software | Seen |
|---|---|
| ROM 2.0, 3.02, 3.03 without a disk | The name of 2.0; "Please insert a diskette" of the others, on HRG and (3.03) UHRG |
| System 2 (CP/M-86, START 2.1) | The menu, chosen from with the keyboard; the lists of programs and files; the keyboard's sound |
| MS-DOS 3.20 (June 1987) on the Compis II | Starts, asks for the date and time, takes what is typed |

Our own test ROM (`tests/roms/compis`) tests RAM, the graphics chip's memory and figures on both boards, all the
timers, the 8255, the 8274, the clock, the 8087, the keyboard both ways and every key, with a program of ours in the
keyboard.

## 9. Open items

In the issue tracker, under [`core: compis`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+compis%22).

## 10. References

- MAME `src/mame/telenova/compis.cpp` and `src/devices/bus/compis/` (BSD-3-Clause): the ports, the boards and the keyboard.
  Ported; see [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md).
- Tekniska museet's photograph of a Compis, for the keyboard's rows.

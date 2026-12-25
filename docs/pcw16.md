<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Amstrad PcW16

Amstrad's last word processor, of 1995: a Z80 at 16 MHz with a desktop, a mouse, and its documents in flash memory. It has nothing in
common with the PCWs before it but the name. Core id `pcw16`.

## 1. Status

Seen to work (2026-12-25):

- **Amstrad's system 1.12:** set up from its rescue disk, and then the word processor (a document typed and printed), the calculator
  and the file manager with a floppy.
- **CP/M 2.2 and 3.1** (John Elliott's), from the program disk and their start-of-day disks.
- **Our own test ROM:** every key, the mouse, both memories in every size, and every mode of the picture.

## 2. Using it

- **The first start** needs the *OS rescue disk* in the drive: the machine copies the rest of its system into the flash memory, asks for
  the date, a name and an address, and fits its letters to a printer. It is kept with the core's save RAM, so that this is done once.
- **Later starts** come to the desktop by themselves in about 25 seconds.
- **The coloured keys** are a PC's: Stop is Esc, Blue F9, Yellow F10, the green tick F11 and the red cross F12. The on-screen keyboard has
  their names. Enter answers most questions like the tick.
- **Programs on a disk:** `Tasks`, `Run External Program...`, then `Disc`. By keys: Alt+T, R, Tab, Tab, Space, the tick.
- **CP/M:** run *CPM for the PCW16* from its program disk, change to a start-of-day disk when it asks, and press the tick.
- **`Standby`** is the switch on the front. It turns the machine off at the desktop. If the system is damaged, the machine asks for the
  rescue disk and that switch, and writes the system again (about four minutes).

## 3. The hardware, as emulated

- **Memory:** four pages of 16K, each from the RAM or the flash memory. The first 64K of the flash can't be written.
- **Waits:** one in every instruction fetch and one more in every access to the flash. While a line is shown the picture takes the RAM
  once in 32 ticks of 48 MHz, and the processor waits when it insists.
- **The picture:** 640 dots in 2 colours, 320 in 4 or 160 in 16, for each of 480 lines by itself, from a table of pointers. 57.14
  pictures a second. It interrupts three times in each.
- **The beeper** is on or off at 3.75 kHz.
- **The floppy controller** is a PC's, with one drive of 1.44M as sold.
- **Two serial ports:** the mouse is on the first, at 1200 baud. The second is free, but the power switch is one of its lines.

## 4. Settings

| Setting | Kind | What it does |
|---|---|---|
| `ram` | sync | 512K, 1M or 2M |
| `flash` | sync | 1M or 2M |
| `second_drive` | sync | a second floppy drive |
| `colour` | sync | a colour monitor, which the chip can drive but nobody sold |
| `clock` | sync | the date and time at the start |
| `beeper_volume` | cosmetic | the beeper |

## 5. Media

A PC's disks of 720K and 1.44M: IMG and IMA (also as `.dsk`), IMD, Teledisk (TD0), HFE and SCP.

## 6. Firmware

Local only: the flash memory as the machine was sold, `pcw045.sys` in MAME's set `pcw16`. The SHA-1 is in
[firmware.md](firmware.md#amstrad-pcw16-pcw16).

## 7. References

- Amstrad, *Anne ASIC Specification*, issue 1.2 (1995), and the calls of its system Rosanne:
  [RetroIsle](https://www.retroisle.com/amstrad/pcw/technical.php).
- MAME `src/mame/amstrad/pcw16.cpp` (GPL-2.0-or-later). Its palette takes green, red and blue for red, green and blue.
- [PcW16 BASIC](https://sourceforge.net/projects/pcw16basic/): a compiler that runs on Windows.

## 8. Open items

- The hard disk that its system has a driver for (IDE, at ports 08h and 10h), and anything on the free serial port.
- The jumpers (taken as two flash chips with a wait) and the brightness of the three greys are assumed.
- No free photograph for its card.

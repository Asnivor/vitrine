<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ASWAN, SPHINX and SPHINX2

Bandai's chips of the WonderSwan (1999), the WonderSwan Color (2000) and the SwanCrystal (2002): all of the console but its
cartridge.

| File | What is in it |
|---|---|
| `aswan.h` | `Aswan<Board>`: the memory, the ports, interrupts, timers, DMA, the serial port and the keys, round a V30MZ |
| `aswan_video.h`, `.cpp` | two layers, a window for each, 128 sprites, the greys and the colours, line by line |
| `aswan_sound.h`, `.cpp` | four waves of 32 steps, samples, the slide, the noise, the later chips' voice for headphones |
| `aswan_eeprom.h`, `.cpp` | the port of a serial EEPROM: the console's own, and the one in a cartridge |

The picture, the sound, the EEPROM and the ports are ported from Mesen2 @ b9fa69ddc6 `Core/WS/*` (GPL-3.0, by Sour); the waits, and the
interrupts that keep asking, from ares @ 620acad1fa `ares/ws/*` (ISC).

- A line has 256 clocks. A picture has 159 lines, or as many as the program says.
- A layer's line is drawn as it is shown. The sprites are those that the table had at line 142 of the picture before.
- The general DMA stops the processor for five clocks and two for each word, the sound's for seven or more for each sample.
- `set_boot_rom()` takes the console's own program. Without it `power_on()` leaves the chip as that would.

## Open

- The LCD's own signs (the battery, the speaker, held level or upright) aren't drawn. `AswanVideo::segments()` has them.
- How long the EEPROM is busy hasn't been measured. We have the few clocks that Mesen has.
- The serial port sends into nothing, at the right speed, and nothing ever comes in.
- The contrast that the first console's wheel sets, and the later ones' switch for more of it.

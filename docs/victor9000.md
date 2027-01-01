# Victor 9000 (Sirius 1)

Core id `victor9000`: the machine Chuck Peddle designed after the PET, sold from 1982 as the Victor 9000 and, by ACT in
Britain and others in Europe, the Sirius 1. It ran MS-DOS and CP/M-86 before IBM's PC reached Europe, and isn't
compatible with it.

## 1. Status

Written (2026-12-23).

## 2. The hardware as emulated

- **Processor.** An 8088 at 5 MHz; 128K to 896K.
- **Display.** An HD46505S reads cells at &F0000. Each names a pattern of 16 x 16 dots in memory, so 800 x 400 dots can
  all be drawn. Brightness and contrast are the machine's own, set by its keys.
- **Disks.** Two 5.25-inch drives that write Commodore's GCR and turn slower towards the outside, so a side holds 612K.
  An 8048 running its own ROM keeps their speeds; three 6522s do the rest.
- **Keyboard.** An 8021 running its own ROM, over a serial line of three wires.
- **Sound.** A codec: an MC6852 sends the bits and an HC-55516 makes speech or tones of them.

## 3. Media

`.img`: the sectors in order, one side (626,688 bytes) or two (1,224,192), reading and writing. The ROM starts the disk
in drive A by itself: nothing is typed.

`.a2r`: Applesauce's flux captures, reading. What the machine writes comes out as `.img`.

## 4. Firmware

All local only: two versions of the boot ROM (`universal`, the default, and `old`), the 8048's, the GCR decoder and the
keyboard's. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

Our own test ROM (`tests/roms/victor9000`) needs nobody's. It tests RAM, the display's memory in both kinds of cell, the
brightness, the codec, and shows the keys. The two small processors have programs of ours and the disk controller a table of
ours, so what their real ones do isn't tested by it, only the wiring.

## 5. Notes

- Of the four `.a2r` captures tried, three give the same sectors as their `.img` files, every one of them. The fourth
  (*MS-BASIC 1.25-2.5*) has 28 sectors that can't be read in any of its captures.

## Open items

In the issue tracker, under [`core: victor9000`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+victor9000%22).

## 6. Sources

MAME's `victor9k.cpp`, `victor9k_fdc.cpp`, `victor9k_kb.cpp` and `victor9k_dsk.cpp` (Curt Coder, BSD-3-Clause), and the
ROMs, disassembled.

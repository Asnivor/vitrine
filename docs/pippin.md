<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Bandai Pippin

Core `pippin`, in `src/cores/pippin/`: the console that Apple designed and Bandai sold from 1996, as the Atmark in Japan and as
the @WORLD in America. It is a small Power Macintosh whose system software comes on each game's disc. One model, as the two differ in
their colour only.

## The machine

| Part | Where |
|---|---|
| PowerPC 603 at 66 MHz | `devices/cpu/ppc603` (ours): an interpreter, and a recompiler with the same results (a setting, on) |
| Aspen: memory, the PCI bus's settings | `pippin.cpp` |
| Taos with 1M: the picture | `devices/video/taos` |
| Grand Central: interrupts, eleven DMA channels | `devices/io/grand_central`, `devices/io/dbdma` |
| MESH, with the CD drive as target 3 | `devices/storage/scsi/controllers/mesh`, `devices/storage/scsi/apple_cd` |
| a second SCSI bus (53C94) and two serial ports, with nothing on them | `devices/storage/scsi/controllers/ncr53c96`, `devices/io/z8530` |
| AWACS: the sound | `devices/sound/awacs` |
| VIA and Cuda: the Desktop Bus, clock, parameter RAM, an I2C bus, the reset | `devices/io/via6522`, `devices/io/cuda` |
| the pads | `devices/io/adb_gs` (`AdbPippinPad`) |
| 128K of flash for saved games, 8K of battery RAM | `devices/nvram/am29f040`, `pippin.cpp` |

Memory is 5M, of which Apple's software sees 6M with the picture's, and up to 16M more in a dock, which is a setting.

**Time** is counted in the processor's clocks. The VIA and Cuda run up to 5 microseconds behind it until the program looks at them.
The board's clock chip is told nothing about the picture by the ROMs seen: with a monitor the picture has VGA's 25.175 MHz, and with a
television the encoder's fields, 59.94 or 50 a second.

**Origin.** Ported from MAME @ 0e74339f6b (BSD-3-Clause), whose driver is marked as not working, and for Taos and Aspen from
DingusPPC @ 82aa59be4a (GPL-3.0-or-later). The processor, the I2C bus and the machine's timing are ours. Each part's README names its files.

**ROMs.** Four versions are known: 1.0 (four chips), 1.2, 1.3 and the golden master of 1.3. ROM 1.3 is needed, the others are a setting.
Cuda's own program is needed too. See `docs/firmware.md`. The ROM checks a disc's signature and turns away one that Apple didn't
sign; 1.3 is said to let everything through.

**The pad** has a trackball, a direction pad, four coloured buttons, two shoulder buttons and three small ones. The shoulder buttons are
the mouse's button in most programs. The ball is an axis of movement, on the mouse and on a gamepad's stick.

## Checked

- `tests/roms/pippin`: our own ROM and Cuda program: 48 checks of the processor (whole numbers, floating point, exceptions, block
  registers, page table, decrementer), the DMA channel with sound, a disc read and played, all three outputs, all four ROMs' sockets.
- `[pippin]`: each ROM up to its request for a disc, both televisions, the ball and a button in the Navigator CD's menu, five discs, a
  film with its sound, a state's replay, a trace.
- Eight discs, a look at each on 29 December 2026: Gundam Tactics, Thomas (*Hashitte Asobou! Kikansha Thomas*), Tunin' Glue, Shichi
  Sokusen, TV Works, the Navigator CD, the Network CD and the Tamagotchi CD-ROM start. The dump of L-Zone that archives have is the Windows
  version's, and is turned away.

## Open

- The processor does one instruction at a time, where the real one often does two, and its caches' waiting is an estimate.
- The CD drive's seek times are a guess for a quadruple-speed drive of its time.
- The picture is drawn at the frame's end. The filter that Taos has for televisions is missing.
- The dock with the floppy drive, the keyboard, the modem and the network.
- Which of Grand Central's lines the picture's interrupt is on. The ROM doesn't use it.

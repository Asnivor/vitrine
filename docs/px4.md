# Epson PX-4 and PX-4+

The core `px4` (`src/cores/px4`): Epson's smaller CP/M portable of 1985, the HC-40 in Japan, and the PX-4+ with a RAM disk.

## Status

Runs, with its tests and a test ROM of our own. Nothing was compared with a real machine.

## The machine

- **Processor:** a CMOS Z80 at 3.6864 MHz (a crystal of 7.3728 MHz). A frame is 51,200 cycles: MAME's 72 a second.
- **Memory:** 64K of RAM. Port 05 lays the 32K ROM over its lower half, or 8K, 16K or 32K of a ROM capsule below E000.
- **Display:** 240 x 64 dots from RAM, 32 bytes to a row. Port 08 says where, port 09 the first line and whether it is on.
- **Interrupts:** the uPD7508, a character received, the cassette's signal, the counter (614,400 Hz) coming round. IM 2.
- **uPD7508:** as in the [PX-8](px8.md): keyboard, clock, switches and power. Its program was never dumped, so its commands are
  carried out directly.
- **Serial unit:** in a gate array, 75 to 38,400 baud, connected by port 18 to the RS-232 connector or the line for disk drives.
- **Loudspeaker:** one bit. **Printer:** the parallel connector; what is sent is in the printer's file.
- **PX-4+:** a RAM disk of 128K at ports 90 to 94, kept like the memory.

## Power

**On/Off** (Home) is the slide switch, **Reset** the reset button, and **Power** takes the batteries out. The memory is kept with the
machine between sessions, as in the PX-8.

## Media

- **ROM capsules:** two, the drives B: and C:. `.rom` and `.bin` images of 2K to 32K.
- **Disks:** with **Disk drives** set to TF-20, two 5.25" drives of 280K. The PX-4's program speaks Epson's protocol byte by byte, and
  the core has the drives' side of it: the call, the header, the text and the answers. The mechanics' times are estimates.
- **Cassettes:** `.wav` and `.csw` recordings through the external connector, with its motor relay. None with software is known.

## Not there

- Cartridges: the printer, the microcassette, the modem. The RS-232 connector and the bar code reader have nothing on them.
- The item keyboard, and the Japanese ROMs, which aren't dumped.

## Sources

- MAME's `px4.cpp` (Dirk Best).
- F. J. Kraan's description of Epson's serial protocol, with a dump of a PX-4 and a drive that the tests repeat (electrickery.nl).
- The ROM, disassembled for the exchange with the uPD7508, the cartridge's select line and the serial routines.

## Open items

In the issue tracker, under [`core: px4`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+px4%22).

# What the CP/M machines share

The Osborne, the Kaypro, the Epson QX-10, the Xerox 820, the Zorba, the Bondwell, the Attache, the Visual 1050, the Piccolo, the
Partner and the Ampro are each a Z80 with floppy drives and a screen or a terminal. This
folder has what their cores have in common; it isn't a core.

- `cpm_machine.h`: `CpmMachine<Derived>`, the part of a core that is the same for all of them: the CPU and its link,
  the frame loop, the media bay's two floppy drives, the disk panel, the power and reset buttons, the debugger's, tracer's
  and disassembler's views, and the savestate of all that. The machine is a template argument, so the CPU reaches its
  bus without virtual calls.
- `floppy_board.{h,cpp}`: `FloppyBoard`, a WD1793 with READY tied and its drives' motors run by latches, as in the
  Osborne and the Kaypro. It can be a WD1797 or an FD1771, take READY from the drives, and run at the 8-inch rate. The chip is the shared `devices/storage/floppy/controllers/wd1772` in its WD1793 mode.
- `hard_disk_machine.h`: `HardDiskMachine<Derived, Image>`, the same with a slot for a hard disk's images.
- `daisy_chain.h`: the Z80's interrupt chain over the machine's Zilog chips, and the RETI that ends an interrupt.
- `raster_clock.h`: when each line of the picture starts, for dots with a crystal of their own.
- `serial_clock.h`: a COM8116 baud rate generator for the two channels of an SIO.
- `mono_screen.{h,cpp}`: a monochrome picture with its border and the setting for the phosphor's colour.
- `key_caps.h`: the pieces that some of the on-screen keyboards are made of.
- `tests/cpm_test_support.h`: what the cores' tests use: the local ROMs and disks, typing, and reading the screen.

`CpmMachine` also gives the printer service, for the machines with a parallel port.

The disks' layouts are in `src/devices/storage/floppy/formats/cpm/`. All of this is Vitrine's own.

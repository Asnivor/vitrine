# What the CP/M machines share

The Osborne, the Kaypro and the Epson QX-10 are each a Z80 with two floppy drives and a screen. This folder has what
their cores have in common; it isn't a core.

- `cpm_machine.h`: `CpmMachine<Derived>`, the part of a core that is the same for all three: the CPU and its link, the
  frame loop, the media bay's two floppy drives, the disk panel, the power and reset buttons, the debugger's, tracer's
  and disassembler's views, and the savestate of all that. The machine is a template argument, so the CPU reaches its
  bus without virtual calls.
- `floppy_board.{h,cpp}`: `FloppyBoard`, a WD1793 with READY tied and its drives' motors run by latches, as in the
  Osborne and the Kaypro. The chip is the shared `devices/storage/floppy/controllers/wd1772` in its WD1793 mode.
- `key_caps.h`: the pieces that the three on-screen keyboards are made of.
- `tests/cpm_test_support.h`: what the three cores' tests use: the local ROMs and disks, typing, and reading the screen.

`CpmMachine` also gives the printer service, for the machines with a parallel port.

The disks' layouts are in `src/devices/storage/floppy/formats/cpm/`. All of this is Vitrine's own.

# The Acorn Electron core

The Electron (1983) and its expansions: the Plus 1 (two cartridge sockets, the analogue joystick port, the printer
port) and the Plus 3 (the WD1770 disc interface and ADFS, with an optional 1770 DFS). See `docs/electron.md` for the
research, the design, the controls, the settings, the media and the tests.

- `machine.{h,cpp}`: the machine: the 6502 against the ULA's clock (ROMs at 2 MHz; RAM and I/O on the 1 MHz edge,
  RAM held while the ULA fetches the screen in modes 0-3), the ULA (its screen modes, interrupts, sound, cassette
  receiver and transmitter, paging), the expansions (and the Plus 1's rear socket's expansion cartridges: the
  Pegasus 400, the Advanced Plus 3/4, the Sound Expansions, ABR and AQR), and the loader acceleration.
- `keyboard.{h,cpp}`: the keyboard matrix and the on-screen keyboard's layout and legends.
- `electron.{h,cpp}`: the core: settings, the controller, the firmware, the media slots and the services.
- `tests/`: the Catch2 tests (`[electron]`); they need the local ROMs and media and skip without them.

## Where it comes from

- The ULA: ElectronFpga by David Banks (`src/common/ElectronULA.vhd`, GPL-3.0), the ULA rebuilt in VHDL from the
  chip's schematics and measured against real ULAs.
- The palette wiring and the loader acceleration: Clock Signal by Thomas Harte (`Machines/Acorn/Electron`, MIT).
- The keyboard matrix, the paged ROMs' map, the Plus 1 and Plus 3, the expansion cartridges: MAME
  (`src/mame/acorn/electron.cpp`, `src/devices/bus/electron/plus1.cpp`, `plus3.cpp`, `cart/*.cpp`, BSD-3-Clause).

See THIRD-PARTY-NOTICES.md.

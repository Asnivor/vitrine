# Casio PV-2000 core

The Casio PV-2000 ("Rakuga Kids"), core id `pv2000`. The design, research, test results and open items are in
[`docs/pv2000.md`](../../../docs/pv2000.md).

- `pv2000.cpp` / `pv2000.h`: the machine: the Z80 at 3.579545 MHz, the memory map (16K BIOS at &0000, the
  memory-mapped TMS9928A at &4000/&4001, 4K RAM at &7000, the 8K/16K cartridge at &C000), the SN76489A at &40,
  the keyboard and game-control matrix, the cassette interface (port &00 motor/mode, port &60 data paced by
  the bit clock), the services and the factory.
- `keyboard.cpp` / `keyboard.h`: the 10 x 8 matrix and the on-screen keyboard's rows and legends.
- `tests/pv2000_tests.cpp`: the BIOS boots its menu and BASIC, `PRINT 6*7` answers `42`, determinism and
  savestates, cartridges (MAME's software list), SAVE/LOAD round-trips through CSW and WAV, and the hidden
  cartridge survey.

It reuses the shared `devices/cpu/z80`, `devices/video/tms9918`, `devices/sound/sn76489`,
`devices/sound/synth`, and the tape deck and formats. MAME's `pv2000.cpp` (BSD-3-Clause, Wilbert Pol) was read
and its port wiring and keyboard matrix ported; the BIOS's own code was disassembled for the keyboard scan,
the VDP's NMI, the keyboard-change IRQ and the cassette routines. See `THIRD-PARTY-NOTICES.md` and
`licenses/MAME-pv2000-BSD-3-Clause.txt`.

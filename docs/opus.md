<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Opus Discovery

Opus Supplies' Opus Discovery (1985) was a disk system for the 48K Spectrum. It had one or two 3.5"
drives, a WD1770, a printer port and a joystick port. Its ROM answers the Interface 1's commands
(`LOAD *"m";1;"name"`, `CAT 1`, `FORMAT`...), and `RUN` with no program loads `run` from drive 1.
Built 2026-11-02.

## Using it

- **Setting:** the sync setting "Disk interface", choice "Opus Discovery". It fits the 48K, 128 and
  +2, like the +D.
- **Firmware:** `zx.opus`, any of MAME's five dumps:
  - v2.2 (the one MAME prefers), v2.22, v2.1;
  - MegaSoft's QuickDOS 2.31;
  - Paul Cheffings' EXCOM 2.28.
  - TOSEC has v1.2, v2.2 and v2.22. TOSEC's "v1.2" is MAME's 2.1, the same SHA-1.
- **Disks:** the "Disk (D1)" and "Disk (D2)" slots take OPD/OPU images.
  - An OPD holds 40 tracks of 18 256-byte sectors numbered from 0, the first side's tracks then the
    second's: 180K or 360K. This is MAME's `opd_dsk` layout (`devices/storage/floppy/formats`:
    `flux_from_opd`, `opd_from_flux`).
  - The flux and sector formats every drive takes (DSK, HFE, SCP, IPF, UDI, FDI) work too.
- **Write-back:** a written disk goes back as an OPD (`devices::opd_from_flux`).
- **Printer:** its port goes to the session's printer sink, as the +D's does: a byte for each
  strobe. This hasn't been tried with the ROM's own printing yet.

## The hardware, as built

It's a third kind of `MgtInterface` (`src/cores/zxspectrum/hardware/mgt_interfaces.*`), sharing the
+D's drives, WD177x model, slots and disk panel. MAME's `bus/spectrum/opus.cpp` was read for the
wiring; the code is Vitrine's own.

- **Paging:**
  - An opcode fetch from &0008, &0048 or &1708 pages it in after the fetch; the fetch itself reads
    the Spectrum's ROM.
  - A fetch from &1748 pages it out.
- **Memory while paged in:**

  | Range | What |
  |---|---|
  | &0000-&1FFF | Its 8K ROM |
  | &2000-&27FF | 2K RAM |
  | &2800-&2FFF | The WD1770's four registers |
  | &3000-&37FF | A 6821 PIA (`devices/io/mc6821`) |
  | &3800-&3FFF | 2K more RAM (QuickDOS's) |

  Nothing answers on I/O ports.
- **The PIA:**
  - Port A drives the controller: bit 1 low selects drive 1, bit 0 low drive 2; bit 4 is the side;
    bit 5 is single density.
  - Port A bit 6 is the printer's BUSY (read low: ready) and bit 7 enables the joystick.
  - Port B is the printer's data and CB2 its strobe: a byte prints as CB2 falls.
- **The NMI:** the WD1770's DRQ is the Z80's NMI. After each instruction the controller is brought up
  to time and DRQ put on the NMI line; a rising edge is taken there. The ROM moves each byte in its
  NMI handler, paged in at &0066.
- **The WD1770:** the WD1772 model with the 1770's step rates (6, 12, 20 or 30 ms).
- **Not modelled:** the joystick port (Kempston-like, read at ports with A5 low while PIA bit 7 is
  low). The machine's own Kempston setting serves.

## Tests

- **Opus Discovery** (`src/cores/zxspectrum/tests/mgt_interface_tests.cpp`, local): on a 48K, `RUN`
  boots TOSEC's Opus disk of Bradway's Disc Manager to its "OPUS MANAGER" menu (Disc Doctor, File
  Transfer, Disc to Tape...).
- **Determinism** with it fitted.
- `devices/io/mc6821/tests/`: the PIA's registers and CB2.

The ROMs and disks are local, in `tests/data/local/firmware/zxspectrum` and
`tests/data/local/zx/opus`.

# Polycorp Poly

Core id `poly1`: the Poly-1 and Poly-2 of Polycorp, New Zealand (1981), made for schools: colour teletext and graphics,
BASIC in ROM and no disks of their own, for those are at the other end of a network, in the Proteus.

## 1. Status

Built (2026-12-24):
- **Five models**, by their ROMs, with the keyboards of the Poly-1 and the Poly-2.
- **The Proteus**, the network's server, as a second machine with its own 6809, ROM and two 8-inch drives. One Poly is
  on its network. The development Poly has its own 5.25-inch drives instead.
- **Picture.** Two teletext and two graphics pages, one over another or mixed.
- **Sound.** The beeper.
- **Disks** in FLEX's layout, read and written.
- **Services.** Memory domains (the Poly's and the server's), registers, 6809 disassembler, tracer and hooks, on-screen
  keyboard, drive lights.

## 2. The machines

| `model` | ROMs | System disks |
|---|---|---|
| `poly1-34` | BASIC 3.4 | Those of version 2, dated 1983 |
| `poly1` | BASIC 2.3 | `demo.dsk` gets to its date prompt; with two others tried the screen fills with one character |
| `poly2` | BASIC 3.1 | Version 3.0 |
| `poly2-30` | BASIC 3.0 | Version 3.0 |
| `polydev` | BASIC 3.4 and a system ROM for drives | The small disks |

A system disk calls into the ROMs it was made for, so it needs their version. On the wrong model it stops, or the Poly
says "STANDALONE POLYBASIC" when nothing answers.

## 3. The hardware as emulated

- **Poly.** A 6809 at 1 MHz in one of two modes, each with its own memory: the system's, with the devices and the system
  ROM, which every interrupt and SWI enters, and the user's, through a map of 8K pages. 112K of RAM.
- **Network.** An MC6854 at each end. The server's MC6840 gives the clock, sixteen edges to a byte. The server asks each
  Poly in turn, and the system is loaded over it.
- **Proteus.** A 6809 at 1 MHz, an FD1771 and 8-inch drives. Each took only the system disks with its own serial number;
  `serial_number` turns that off.

## 4. Firmware

All local only. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `poly1-34` | |
| `serial_number` | sync | any | Or only the disks of this ROM's Proteus |
| `volume` | cosmetic | 50 | |

## 6. Media

| Slot | Files |
|---|---|
| Disk 1, Disk 2 | `.dsk`, FLEX |

Put a system disk in drive 1.

- **`poly1-34`, `polydev`**: type any initials, Enter, and Enter for the password. Some disks have their own users and
  ask again.
- **The others**: press a key.
- Then the date (`01,01,83`) and the time (`12,00`), each with Enter. A games disk shows its menu, others BASIC's
  `Ready`.

Without a disk the same keys give BASIC alone.

## 7. Checked with

| Disk | Model | Result |
|---|---|---|
| PolyNetSys, Games version 2 | `poly1-34` | The games' menu; Battleships runs |
| Demo, Demonstration | `poly1-34` | The presentation runs |
| Pascal programming | `poly1-34` | `Ready` |
| Maths 1, WL Music 1 | `poly1-34` | Ask for initials again: they need a user of theirs |
| Artist, My games, TSC Text Processor | `poly1-34` | No system on them: for drive 2 |
| System disk 3.0 (both files) | `poly2-30` | The date prompt |
| Games version 3.0 | `poly2-30` | After the logon, the menu of its games |
| Polysys5 | `polydev` | Its system, then BASIC 3.4 |

BASIC 3.4 alone: calculates, draws lines in the graphics pages, and `SOUND` is heard.

Tests: `[poly1]` (`src/cores/poly1/tests/`).

## 8. Not done

- **The Proteus's Z80**, and with it CP/M.
- **More than one Poly** on the network.
- **The serial port's** cassette interface.
- **A model card**: no free photograph was found.

## 9. References

- *Poly-1 Technical Manual* and *Proteus Technical Manual* (Polycorp).
- MAME `src/mame/skeleton/poly.cpp` (BSD-3-Clause, Robbbert and Nigel Barnes): the ROMs' crossed lines, the development
  model.
- The Poly Preservation Project (Andrew Trotman): listings of the ROMs, disks, manuals.

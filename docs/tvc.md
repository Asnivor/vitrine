# Videoton TV-Computer (`tvc`)

The core was first written from the firmware and MAME's smaller TVC files, without MAME's machine driver. On 2026-12-27 it
was gone through again with that driver (`src/mame/videoton/tvc.cpp`) beside it, which corrected the colours, the memory
pages, the interrupts, the joysticks, the keyboard and the disk card.

## Machines

| `model` | Model | Firmware |
|---|---|---|
| `tvc64` | TVC 64, BASIC 1.2 (1985) | D4 lower 8K, D3 upper 8K, D7 extension and start |
| `tvc64p` | TVC 64+, BASIC 2.2 | D6 lower, D4 upper, D7 extension |
| `tvc64p21` | TVC 64+, BASIC 2.1 | D6 lower, D4 upper, the 2.2 set's D7 |
| `tvc64pru` | Russian TVC 64+ clone | its own D6, D4 and D7, and its own keyboard |

## Hardware as emulated

* **Processor and memory:** a Z80 at 3.125 MHz. Port 02 says what is in the four 16K pages. Page 0: the main ROM, the
  cartridge, RAM, or on the 64+ a bank of picture memory (bits 3 and 4). Page 1: RAM. Page 2: picture memory or RAM (bit 5).
  Page 3: the cartridge, the main ROM, RAM, or the selected card slot with the extension ROM above it (bits 6 and 7). Port 03's
  top bits select the slot. The 64+ has 64K of picture memory, in four banks that port 0F chooses.
* **Picture:** a 6845 with 100 characters a line, 314 lines: 512 x 240 dots in a 640 x 288 frame at 49.76 Hz, drawn character by
  character at the beam. Port 06 sets 2, 4 or 16 colours. A colour is blue, red, green and intensity, from bit 0 up. The
  palette is at ports 60 to 63, and the border at port 00 has its four bits at 1, 3, 5 and 7 (`POKE 2895,n` sets it: the
  interrupt handler writes that byte).
* **Interrupts:** the 6845's cursor output, on the picture's last character, and the tone timer both set one flip-flop. Any
  write to port 07 clears it. Port 59 bit 4 shows it.
* **Sound:** the machine's own tone generator (ports 04 to 06): 195312.5 / (4096 - pitch) Hz, sixteen volumes. Reading port 5B
  starts its divider again, which the tape routines rely on.
* **Keyboard and joysticks:** a 10 x 8 matrix. The first joystick is line 8, which the keyboard's own cursor stick is on too,
  the second line 9; each has two buttons. The layout is from a photograph of the machine, checked against the ROMs' own key
  tables. Which of the Russian clone's DC and IC keys is which is an assumption.
* **Printer:** port 01 holds the character and bit 7 of port 06, going low, is the strobe (the ROM's own routine). It is
  always ready. What is printed (`LPRINT`, `LLIST`) goes to the host.
* **Cassette:** a write to port 50 turns the output over. With `accelerate_loaders` (on by default) the ROM's waits for an
  edge, and its sleep between edges until the tone generator's interrupt, are cut short and the tape moved on by as much.
  `.cas` files become the machine's own tones as MAME makes them.
* **Cartridges:** 8K (twice) or 16K.
* **HBF disk interface:** the card in slot 0: 16K of ROM in 4K banks, 4K of RAM, a WD1793 and two 5.25 inch drives, 360K or 720K.

## Loading

* The title waits for a key, then BASIC starts. A tape loads with `LOAD`.
* With the disk interface fitted, `LOAD "NAME"` reads `NAME.CAS` from the disk and `SAVE` writes one. `EXT 2` opens VT-DOS
  (`DIR`, `FORMAT A:`; a name typed there loads and runs). `FORMAT` takes over five minutes of the machine's time.
* The game shelf fits the interface for a disk and types the `LOAD`. Where it can't tell which program is meant, it lists the files.

## Firmware

Local files live in `tests/data/local/firmware/tvc/<MAME set>_<file>`; the firmware manager
resolves them by SHA-1. All are required by the models that use them.

| Requirement id | File | Size | SHA-1 |
|---|---|---|---|
| `tvc64.d4` | `tvc64_tvc12_d4.64k` | 8192 | `c333318c1c6185aae2d3dfb86d55e3a4a3071a73` |
| `tvc64.d3` | `tvc64_tvc12_d3.64k` | 8192 | `d9a1905cf55c532b3380c83158fb5254ee503829` |
| `tvc64.d7` | `tvc64_tvc12_d7.64k` | 8192 | `54b29c9ca9942f04620fbf3edab3b8e3cd21c194` |
| `tvc64p.d6` | `tvc64p_tvc22_d6.64k` | 8192 | `bdc7eda5fd53f806dca8c4929ee498e8e59eb787` |
| `tvc64p.d4` | `tvc64p_tvc22_d4.64k` | 8192 | `e5c8a6db506836a327d901387a8dc8c681a272db` |
| `tvc64p.d7` | `tvc64p_tvc22_d7.64k` | 8192 | `abf119cf947ea32defd08b29a8a25d75f6bd4987` |
| `tvc64p21.d6` | `tvc64p_tvc21_d6.64k` | 8192 | `7b27a91504dd864170451949ada5f938d6532cae` |
| `tvc64p21.d4` | `tvc64p_tvc21_d4.64k` | 8192 | `c8ca8d5a4d092604de01e2cafc2a2dabe94e6380` |
| `tvc64p21.d7` | `tvc64p_tvc22_d7.64k` | 8192 | `abf119cf947ea32defd08b29a8a25d75f6bd4987` |
| `tvc64pru.d6` | `tvc64pru_tvcru_d6.bin` | 8192 | `9bebb6c8f03f9641bd35c9fd45ffc13a48e5c572` |
| `tvc64pru.d4` | `tvc64pru_tvcru_d4.bin` | 8192 | `665a1b8c80b6ad82090803621f0c73ef9243c7d4` |
| `tvc64pru.d7` | `tvc64pru_tvcru_d7.bin` | 8192 | `c49662af9f6653347ead641e85777c3463cc161b` |
| `tvc_hbf.vtdos11` | `tvc_hbf_hbf.rom` | 16384 | `96c4154c04086c537ae1272fe051a256d2f5be3f` |
| `tvc_hbf.upm` | `tvc_hbf_d_tvcupm.128` | 16384 | `f92df6074b07f5f19e8c96ff1315da0cfeec9f74` |
| `tvc_hbf.vtdos12` | `tvc_hbf_d_tvcdos.128` | 16384 | `07bf39b633a564f98dd4b2e93bd889501b341550` |

The TVC 64+ BASIC 2.1 uses the 64+ set's D7 (`tvc22_d7.64k`) because no separate 2.1 D7 dump is
present.

MAME's fourth disk ROM, `d_dos12.128`, isn't offered: every second 2K of it repeats the one before, so it is a bad dump
of `d_tvcdos.128`, and a machine with it shows a black screen. `d_tvcdos.128` calls itself VT-DOS 1.2 and `hbf.rom` VT-DOS 1.1.

## Controls

* **Keyboard:** the machine's keys under their legends (`Key A Acute`...); the Russian clone has its own set.
* **Joysticks:** `P1` and `P2` `Up`, `Down`, `Left`, `Right`, `Fire`, `Fire 2`.
* **Tape:** `Play Tape`, `Stop Tape`, `Rewind Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`.
* **Power:** `Reset`, `Power`.

## Settings and media

* `model`; `hbf`, the disk interface (off); `hbf_rom`: `vtdos11` (default), `vtdos12` or `upm`. `volume` is 0 to 100.
* Slot 0 tape: `.cas`, `.wav`, `.csw`, `.tzx`; recordings come out as `.csw`. Slot 1 cartridge: `.bin`, `.crt`, `.rom`. Slots 2 and 3, with the
  interface: `.dsk`, `.img`.

## Tests

`src/cores/tvc/tests/tvc_tests.cpp`, with the real firmware (they skip without it), and our own ROM, `tests/roms/tvc`. Tried by eye
on 2026-12-27: all nine game cartridges of MAME's list start, and some twenty of its 838 disks.

## Open items

In the issue tracker, under [`core: tvc`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+tvc%22).

## Sources

* MAME (BSD-3-Clause): `videoton/tvc.cpp`, `tvc_a.cpp`, `tvc_cas.cpp`, `tvc_dsk.cpp`, `bus/tvc/hbf.cpp`; see
  `licenses/MAME-tvc-BSD-3-Clause.txt` and `THIRD-PARTY-NOTICES.md`.

# VTech Laser 110/200/210/310 and Dick Smith VZ-200/VZ-300

**Status (2026-12-14).** Working: every model boots to its BASIC and answers a typed `PRINT 6*7`; the MC6847
picture (text, semigraphics, the 128 x 64 colour graphics mode, CSS, the VDG border) through a PAL 312-line frame;
the keyboard matrix and on-screen keyboard; the joystick interface; the speaker; `.vz` snapshots (BASIC and
machine code) and real software from them; the VZ DOS disk controller with `.dsk` images (DOS boots, `DIR` lists a
disk, a program loads and runs); the cassette (`CLOAD` loads TOSEC's `.cvz` tapes through the ROM at normal
speed, and `RUN` runs them); disk write-back (a DOS `SAVE` splices its flux into the track, decodes the sectors and comes back through `MediaBay::written`, and the written tracks go in savestates); savestates and determinism. **Partial:** no loader acceleration. Not attempted (out of scope): the Laser 310 SHRG modification, the light pen, the
printer and the other I/O expansions, the Laser 2001 and the CreatiVision.

## The machines

| Model setting | Machine | RAM | ROM | Notes |
|---|---|---|---|---|
| `Laser110` | Laser 110 | 2K at &7800 | 16K: `vtechv12.u09` + `u10` | monochrome VDG output (MAME's `set_black_and_white`) |
| `Laser200` (default) | Laser 200 | 2K | as the 110 | colour; the same ROMs as the 110 |
| `Laser210` | Laser 210 | 6K at &7800-&8FFF | 16K: `vtechv20.u09` + `u10` | |
| `VZ200` | Dick Smith VZ-200 (Oceania) | 6K | Enhanced BASIC V1.01 (`vz200_v101.u9`) + BASIC V2.0's high half (`vtechv20.u10`) | MAME's VZ-200 BIOS 1 layout |
| `Laser310` | Laser 310 / VZ-300 | 16K at &7800-&B7FF | 16K `vtechv20.u12`, or the V2.1 hack `vtechv21.u12` | CPU 3.546894 MHz (17.734475 MHz / 5); the `rom` setting picks the BASIC |

The memory expansion (sync setting `memexp`): none, the 16K module (110/200 at &8000-&BFFF, 210 at &9000-&CFFF,
310 at &B800-&F7FF), or the 64K module: a fixed 16K at &8000-&BFFF and a banked 16K at &C000-&FFFF, bank chosen by
an OUT to port &70-&7F (MAME's `memory.cpp`).

The disk controller (`disk`): the VZ DOS ROM at &4000-&5FFF and the controller at ports &10-&13, with two 5.25"
drives. The joystick interface (`joystick`): two joysticks read at &20-&2F (MAME's `joystick.cpp`).

## The hardware as emulated

- **CPU and time.** Z80 at 3.5795 MHz (110/200/210/VZ200) or 3.546894 MHz (310). The machine's clock is the CPU
  T-state; the VDG's tick is four of them. A frame is the VDG's 262-line field with the PAL circuit's two blocks of
  25 blank lines (the VZ-300 manual's "Sync Generation" section, the same circuit as the Dragon's): 312 lines of
  912 ticks. `refresh_rate()` is `4 * cpu_hz / 284544`, about 50.32 Hz for the 3.5795 MHz models and 49.86 Hz for
  the 310. The picture keeps 720 of the VDG's line samples by 280 lines (the Dragon's PAL window), with
  `virtual_width` 747 for the PAL pixel aspect.
- **Video.** MAME's `vtech1.cpp` wiring: the MC6847 with GM tied to GM1, INT/EXT grounded, A/G and CSS from latch
  bits 3 and 4, and the video RAM's bit 6 (INV) and bit 7 (A/S) on the VDG's INV and A/S inputs. Text and
  semigraphics, and the 128 x 64 colour graphics of GM1, come from the shared `devices/video/mc6847` (XRoar's).
  The VDG fetches 32 bytes a line from 2K at &7000: a row of 12 lines in text (16 rows of 32 bytes) or 3 lines in
  graphics (64 rows of 32 bytes). The 12 colours are the MC6847 data sheet's Y/B-Y/R-Y values, converted to sRGB;
  the Laser 110 uses their luma as grey.
- **The latch at &6800-&6FFF.** Bit 0 and bit 5 drive the speaker in push-pull, bits 1 and 2 are the cassette
  output, bit 3 the VDG's A/G and bit 4 its CSS.
- **The keyboard read.** The low eight address bits pull the matrix's rows low; the six data bits are the columns
  (active low). Bit 6 is the cassette comparator (low while the signal is high), bit 7 the VDG's field sync. The
  interrupt is the field sync through an inverter, as MAME wires it.
- **Sound.** The speaker's two lines through `StereoSynth` at 48 kHz.
- **Disks.** The VZ DOS controller is a bit-banger (MAME's `floppy.cpp`): a latch at &10 (bits 0-3 stepper phases,
  bit 4/7 drive select, bit 5 write data, bit 6 write request), a shift register at &11, the latching inverter at
  &12 and write-protect at &13. The `.dsk` image is MAME's `vt_dsk.cpp` layout: 40 tracks, 16 sectors of 128 bytes,
  FM at 32.2 us a bit cell, the DOS's interleave; the drive spins at 85 RPM. Reads are flux-exact. A write (latch
  bit 6 low, bit 5 changing) records its flux transitions; when bit 6 goes high they are spliced into the selected
  track over the write's duration (wrapping at the revolution boundary) and the track's FM stream is decoded back
  into sector records, as MAME's `vt_dsk.cpp` `flux_to_image` does. The original track is kept so savestates can undo
  the write, and `MediaBay::written` returns the changed `.dsk`. The DOS ROM's two timed loops are patched at &5678
  and &5688 as MAME's driver patches them.
- **Snapshots.** `.vz` (MAME's quickload): a 24-byte header (16-byte name, type &F0 BASIC or &F1 machine code,
  start address) and the memory image. BASIC patches the program end/variable pointers; machine code sets the PC.
- **Tape.** The `.cas`/`.cvz` bytes are encoded as MAME's VTech 1 waveform (3600 samples a second, a 1 three short
  cycles, a 0 one short then a long cycle) into the shared tape deck's periods in 3.5 MHz T-states. The deck plays
  through the ROM's own loader at normal speed. After the zero that ends the file name, the line is held low for two bit times, as in MAME's encoder and on a real recording: the ROM stops to print `LOADING <name>`, and without the pause it misses the start address.

## References and licences

- The VZ-200 and VZ-300 Technical Reference Manuals (`docs/VZ200TechnicalReferenceManual_djvu.txt` and `docs/VZ300 -
  Technical Reference Manual_djvu.txt` in the reference folder): the memory map, the keyboard matrix, the latch,
  the PAL sync circuit, the disk format and the DOS entry points.
- MAME `src/mame/vtech/vtech1.cpp` (GPL-2.0-or-later, copyright-holders Juergen Buchmueller and Dirk Best): the
  models, ROMs and clocks, the memory maps, the latch, the keyboard read and the `.vz` loader. MAME's
  `src/lib/formats/vt_cas.cpp` (GPL-2.0-or-later, Juergen Buchmueller): the cassette waveform. MAME's
  `src/lib/formats/vt_dsk.cpp` (BSD-3-Clause, Olivier Galibert): the `.dsk` layout. MAME's
  `src/devices/bus/vtech/memexp/floppy.cpp` (GPL-2.0-or-later, Dirk Best and Olivier Galibert): the controller and
  the ROM patch. See `THIRD-PARTY-NOTICES.md` and `licenses/MAME-vtech-BSD-3-Clause.txt`.
- The shared MC6847 device is XRoar's (GPL-3.0-or-later), already documented in `docs/dragon.md`.

## Firmware

All local only, in `tests/data/local/firmware/vtech/`; the core declares the SHA-1s.

| Id | File | SHA-1 | Size | Source |
|---|---|---|---|---|
| `vtech.laser200_u09` | `laser200_vtechv12.u09` | `6aed8872a0818be8e1b08ecdfd92acbe57a3c96d` | 8192 | MAME `laser200` (also `laser110_vtechv12.u09`) |
| `vtech.laser200_u10` | `laser200_vtechv12.u10` | `9d8fb3d24f3d4175b485cf081a2d5b98158ab2fb` | 8192 | MAME `laser200` |
| `vtech.laser110_u09` | `laser110_vtechv12.u09` | same as the 200's | 8192 | MAME `laser110` |
| `vtech.laser110_u10` | `laser110_vtechv12.u10` | same as the 200's | 8192 | MAME `laser110` |
| `vtech.laser210_u09` | `laser210_vtechv20.u09` | `6e66a309b8e6dc4f5b0b44e1ba5f680467353d66` | 8192 | MAME `laser210` |
| `vtech.laser210_u10` | `laser210_vtechv20.u10` | `8f3c8f24f97ebb98f3c88d4e4ba1f91ffd563440` | 8192 | MAME `laser210` and VZ-200's high half |
| `vtech.vz200_u9` | `vz200_vz200_v101.u9` | `eb3f3c8cf0cfa7acd646e89a90a3edf9e556cab6` | 8192 | MAME `vz200` BIOS 1 (Enhanced BASIC V1.01) |
| `vtech.laser310_v20` | `laser310_vtechv20.u12` | `f216c266bc09b0dbdbad720796e5ea9bc7d91e53` | 16384 | MAME `laser310` BIOS 0 |
| `vtech.laser310_v21` | `laser310_vtechv21.u12` | `5ba14a7a2eedca331b033901080fa5d205e245ea` | 16384 | MAME `laser310` BIOS 1 (hack) |
| `vtech.vzdos` | `vtech_fdc_vzdos.rom` | `59d1cbcfa6c5e1906a32704fbf0d9670f0d1fd8b` | 8192 | MAME `vtech_fdc` |

## Controls

The 45 keys as named buttons (`Key A`...`Key Z`, `Key 0`...`Key 9`, `Key Space`, `Key Return`, `Key Shift`,
`Key Ctrl`, `Key Semicolon`, `Key Colon`, `Key Comma`, `Key Period`, `Key Minus`) with the BASIC keyword and CTRL
function legends the machine prints; `Reset`, `Power`; the tape transport (`Play Tape`, `Stop Tape`, `RTZ Tape`,
`Record Tape`, the two block skips and the neighbour tapes); and, with `joystick`, `P1/P2 Up/Down/Left/Right/Fire/
Fire 2`. The arrows are CTRL with M, comma, period and SPACE, as the legends say. `default_bindings()` puts the
letters, digits and punctuation on the PC keyboard (the VZ's `;` and `:` on `;` and `'`).

The on-screen keyboard follows the VZ200's rows (checked against a photograph at review, 2026-12-14):
`1 2 3 4 5 6 7 8 9 0 -`; `CTRL Q W E R T Y U I O P RETURN`; `SHIFT A S D F G H J K L ; :`;
`Z X C V B N M , . SPACE` (SPACE is a key at the bottom right, not a bar), with the keywords above and the
functions below (the `vtech` style in `ui/theme.rcss`).

## Settings

Sync: `model`, `memexp`, `rom` (the 310's BASIC), `joystick`, `disk`. There is no loader acceleration (see Open items).
Cosmetic: `volume`.

## Media

Slots: `tape` (`.cas`, `.cvz`, `.wav`, `.csw`), `snapshot` (`.vz`, applied at once) and, with `disk`, `drive_1` and
`drive_2` (`.dsk`, `.dvz`). Local TOSEC media: 239 `.vz`, 18 `.cvz`, 4 `.dsk` and 5 `.bin` under
`tests/data/local/vtech/tosec/VTech/`.

## Tests and results

`src/cores/vtech/tests/vtech_tests.cpp`, tag `[vtech]` (local files make them skip). At the last run: 12 test cases,
223 assertions, all passing:
- every model boots to its banner and `READY` (local);
- `PRINT 6*7` answers `42` on the Laser 200 and the Laser 310 (local);
- a `.vz` BASIC game loads and runs (`3D Pyramids`, its `PYRAMID HEIGHT` prompt) and a `.vz` machine-code game
  (`Cat, The`) runs (local);
- VZ DOS boots, `DIR` lists the disk's files (local);
- VZ DOS `LOAD` and `RUN` a program from the disk and the screen shows its graphics (local);
- VZ DOS saves a program to disk: `DIR` lists the new file, a fresh machine boots the `MediaBay::written` image and
  `LOAD`/`LIST` reads it back, and savestates keep or undo the write (local);
- the savestate determinism check passes for the Laser 200 and the Laser 310 (local);
- the cassette waveform reads back identically twice; the on-screen keyboard has all 45 keys, each once; the tape transport loads, plays and stops; the joystick interface adds its controls.

`[allcores]` passes (1316 assertions). The picture was checked by dumping PNGs: the Laser 200's green-on-dark-green
`VIDEO TECHNOLOGY / BASIC V1.2 / READY`, the Laser 110's monochrome screen, the VZ-200's inverse `VZ-200 ENHANCED
BASIC V1.01`, the Laser 310's `BASIC V2.0`, the `Cat` graphics picture in the VDG's green border, and the disk
magazine's graphics after `LOAD`/`RUN`.

## Open items

- **The tape round trip works** (2026-12-21): a BASIC SAVE to a blank tape loads back and runs (the test, `[vtech]`, had
  been hidden because it waited for the deck to stop, which never happens on a machine without a motor relay).
- **Loader acceleration.** Tapes load at normal speed (about 5 s for a short BASIC program, a minute for a long
  one). The ROM times every pulse against fixed counts, so a faster tape can't be read; acceleration needs the
  ROM's bit reader hooked (fast-forwarding the deck to each edge while giving the CPU the time it would have
  spent), as the ZX Spectrum and TRS-80 cores do. Then add the accelerated-against-real-time memory test.
- **The fix found at review (2026-12-14).** The worker's `CLOAD` lost the data after the name because the encoder
  lacked MAME's pause after the zero that ends the name, and its eight-times "accelerated" tape was too fast for
  the ROM. The `.cvz` files are ordinary VZ tape byte streams (leader, sync, type, name, addresses, program), not
  snapshots.
- The exact frame rate: MAME's raw screen is 456 x 312 at 8.867 MHz (about 62 Hz); the manuals say 50 Hz, so this
  core follows the manuals' 312-line PAL circuit and the machine's crystals, giving about 50.3 Hz.
- A composite/TV decode (the VZ's modulator) is not offered; the picture is clean VDG RGB. The palette is the data
  sheet's; a measured VZ palette would be better.
- The 64K expansion's overlap with a Laser 210's base RAM is resolved in favour of the expansion (MAME's memory taps
  AND the two); no real module was meant for that combination.

## Decisions

1. **Five models**, including the VZ-200 as its own model with MAME's Enhanced BASIC V1.01 layout, because the
   brief lists a different VZ-200 ROM.
2. **The VDG tick is four CPU T-states** and the frame is the 312-line PAL field, so `refresh_rate()` is exact and
   the CPU and video are one clock. The Dragon's PAL insertion is reused.
3. **The 12-colour palette is the MC6847 data sheet's** Y/B-Y/R-Y values (the same numbers as the Dragon's "data
   sheet" palette); the Laser 110 uses their luma.
4. **`.vz` snapshots are applied at once** from the snapshot slot (no queue), as the ZX Spectrum's snapshots are.
5. **The disk controller is read-only for now**; the DOS ROM patch is kept so the two emulators agree.
6. **The `.cvz` files are tapes**: the VZ emulator's tape byte stream, played through the ROM like a `.cas`.
7. **Disk writes are decoded from spliced flux**, like MAME's flopping image: the written transitions replace the
   track over the write window and the whole track is decoded back into sectors. Savestates carry the written tracks
   and their originals per disk (as the MSX core's `FluxDisk` does).

# Specialist

Core id `specialist`: the computer A. F. Volkov designed in Dneprodzerzhinsk in 1985, published for home builders in the
magazine Modelist-Konstruktor in 1987, with its factory-built relative the Lik, the Specialist M and the Specialist MX.

## 1. Status

Built (2026-12-22):
- **Models.** Specialist, Lik, Specialist M and Specialist MX, with eleven ROM sets.
- **Picture.** 384 x 256 dots at 8 MHz in a 64 us line, 312 lines, 50.08 Hz, with the border a television shows (417 x
  288). In white, with the four- or eight-colour boards, or in the MX's sixteen colours.
- **Keyboard.** The twelve by six contacts, read from either side as the monitors and games do, in the original rows and
  the MX's, with Latin and Cyrillic legends.
- **Sound.** The speaker bit, the MX's 8253 timer, and optionally the cassette output.
- **Tape.** `.rks` files as the monitor's own signal, WAV and CSW; recording. Loads are accelerated by default, with the
  memory the same as in real time.
- **Programs straight into memory** (all but the MX).
- **Disks** (MX): two drives, `.odi` images, reading and writing.
- **Services.** Memory domains, registers, 8080 disassembler, tracer and hooks, on-screen keyboard, media slots, drive
  lights.

## 2. The machines

| `model` | Year | RAM | ROM sets (the first is the default) |
|---|---|---|---|
| `specialist` | 1985 | 48K | Monitor 2, the same for the colour board or with a ROM disk's loader, Monitor 1, Monitor 1 and BASIC |
| `lik` | 1980s | 48K | Lik, two versions (monitor and BASIC) |
| `specialist-m` | about 1990 | 48K | Specialist V5.7 |
| `specialist-mx` | 1991 | 64K and a RAM disk | RAMFOS; BIOS 4.40 with the NC commander, in 12K or 48K |

MAME's names for the MX's ROM files are swapped: its `specimx.rom` holds RAMFOS and its `ramfos.rom` holds BIOS 4.40, by
what they print. The settings use the names on the screen.

## 3. The hardware as emulated

- **CPU.** KR580VM80A (8080) at 2 MHz; the picture's memory cycles don't slow it.
- **Memory.** RAM to &BFFF with the picture at &9000, a byte to eight dots and a column to 256 bytes; ROM from &C000.
  After a reset the ROM answers at every address until the CPU jumps into it.
- **Ports are memory.** The user's PPI at &F000, the keyboard's at &F800; `IN` and `OUT` reach them too, as the 8080 puts
  a port's number on both halves of the address bus.
- **Keyboard PPI.** Port A and the low half of C are the columns, B2 to B7 the rows, B1 the shift key (НР), B0 the tape
  input, C5 the speaker, C7 the tape output. Either side can be the driven one.
- **Colour boards.** Each byte written to the picture takes with it the colour then on C6 and C7 (four inks) or C4, C6 and
  C7 (eight). None of the 160 programs here uses the eighth board's third bit, so four is the default.
- **Specialist MX.** Pages of RAM, RAM disk or ROM, chosen by the address written at &FFFC; system RAM at &FFC0 and the
  devices at &FFE0: both PPIs, a WD1793 with two double-sided drives of 80 tracks and five sectors of 1024 bytes, the
  timer, and the colour register with ink and paper. A register holds the CPU until the disk controller wants a byte.
- **RAM disk.** 64K, as BIOS 4.40 needs: it leaves any byte in the page register, which a larger one takes as the number
  of its 64K. Larger ones are a setting.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md); Monitor 2's three ROMs are required and the others are needed when their set is chosen.

## 5. Controls

"Key ..." buttons carry the keyboard's legends. On the host: F1 to F10 are the keypad's 1 to 9 and 0, F11 the keypad's
point; СТР (clear) is Delete, ЗБ Backspace, ВК Enter, ПС (line feed) End, ПВ (repeat) Ctrl, АР2 Escape and Р/Л (Russian or
Latin) CapsLock. Then the tape's six buttons, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `specialist` | |
| `monitor` | sync | by model | The ROM set |
| `colour` | sync | `4`; `none` for the Lik | The colour board |
| `ram_disk` | sync | `64` | The MX's RAM disk, 64 to 512K |
| `keyboard` | sync | `mx` | The MX's keyboard, or the original one |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 7. Media

| Slot | Files | |
|---|---|---|
| Tape | `.rks`, `.rk`, `.wav`, `.csw` | |
| Program | `.rks`, `.rk` | Not on the MX. Goes into memory once the machine has started, and is run |
| Drive A, B | `.odi` | MX only; 819,200 bytes |

**From tape:**
- *Specialist.* At `PROGRAM ?` press F1 and Enter for the monitor. Type `R`, Enter, and press Play. After the checksum
  and addresses have printed, `G` and Enter runs the program. `W` with two addresses saves.
- *Specialist M.* `R` and `G` as above, without the first step.
- *Lik.* It waits for a tape at once and runs it: press Play. Any top-row key and then Enter gives the monitor.

**From disk (MX, RAMFOS):** Enter past the date, F6 for the disk's catalogue and Enter. The arrows choose a name,
Shift+Enter opens a directory, and F6 then Enter runs a program.

## 8. Checked with

From the software lists' files.

| Program | From | Result |
|---|---|---|
| Xonix | tape, real time and accelerated; Specialist, M, both Liks | Loads with checksum 2A73; plays |
| Mars 2, Pango, Udav, Digger, Kolobki, Treasure 2 | tape, Specialist | Play, with sound and in colour where they have it |
| Lode Runner, Tennis 3, Zoo, Arcanoid | tape, Specialist | Menus and demonstrations right; not played further |
| All 160 `.rks` files | program | Practically all show their title, menu or game; looked at as pictures, not played |
| Pango | program, Lik | Returns to the Lik's monitor; not explained |
| `bst_mx0.odi`: Mars, Digger, Beat 3, Krot, Spaceking, Buran | disk, MX with RAMFOS | Play, with sound |
| `bst_mx0.odi`: Destroyer, Dungeon, Down, Sky Scraper, Fishka, Starwar | disk, MX with RAMFOS | Start; not played further |
| `bst_cpm0.odi` | disk, MX | CP/M 2.2 boots; Bridge Panels starts |
| BIOS 4.40 and NC | ROM | Formats the RAM disk and starts the commander, with 64K |

Tests: `[specialist]` (`src/cores/specialist/tests/`), all with the firmware: each ROM set boots and obeys a typed command,
tapes in both speeds, a recording read back, programs in colour, a game run from disk and a file deleted on it, states and
replay for every model.

## 9. Not done

- **The Specialist's ROM disk** on the user's port: the ROM set that reads one is there, no dump of a ROM disk was found.
- **The MX's other disks** and its later controllers and the MX2: no software or dumps here.
- **The Lik's own photograph and rows.** Its keyboard is shown as the Specialist's.
- **Sound chips** added by later builders.

## 10. References

- The articles in Modelist-Konstruktor 1987, numbers 2 to 7: the circuit and the monitor.
- MAME `src/mame/ussr/special.cpp`, `special.h`, `special_m.cpp`, `special_v.cpp` (BSD-3-Clause): the memory maps, the
  firmware set, the colours and the MX's registers. No code was taken.
- Emu80 v4 (GPL-3.0-or-later): a second opinion on the keyboards, the start-up mapping and the disk register that holds
  the CPU. No code was taken.

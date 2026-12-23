# PMD 85

Core id `pmd85`: the computer that Roman Kišš designed at Tesla Piešťany and Czechoslovak schools taught with from 1985,
its later models, Didaktik's Alfa and the MAŤO.

## 1. Status

Built (2026-12-23):
- **Models.** PMD 85-1, 85-2, 85-2A, 85-3, Didaktik Alfa, Alfa 2 and MAŤO with seven ROMs.
- **Picture.** 288 x 256 dots with attributes, on a television, the RGB socket or a ColorACE adapter.
- **Sound.** The speaker, from its three gates.
- **Tape.** `.ptp`, `.pmd` and `.02b` as the machine's own signal, WAV, CSW, recording; loads are accelerated by default.
- **Modules.** BASIC-G, others in its place, and small ones behind it.
- **Joysticks.** The 4004/482 interface, two sticks.
- **256K expansion** for the 85-2A and 85-3.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, media slots, drive light.

## 2. The machines

| `model` | Year | RAM | ROM | BASIC |
|---|---|---|---|---|
| `pmd85-1` | 1985 | 48K | 4K | Module; `BASIC G` starts it |
| `pmd85-2` | 1986 | 48K | 4K | Module, starts at once |
| `pmd85-2a` (default) | 1987 | 64K | 4K | Module, starts at once |
| `pmd85-3` | 1988 | 64K | 8K | Module, starts at once |
| `didaktik-alfa` | 1986 | 48K | 4K and BASIC | Inside; `BASIC G` |
| `didaktik-alfa-2` | - | 48K | 16K | Inside; hold Shift through a reset for it, the monitor starts otherwise |
| `mato` | - | 48K | 16K | Inside; `BASIC` |

The Didaktik Beta is left out: no dump of its ROM is known.

## 3. The hardware as emulated

- **CPU and RAM.** An MHB8080A at 2.048 MHz. The memory works a clock each for the picture and the CPU: the CPU reads on
  even clocks and writes on odd, and waits one when it comes at the wrong time.
- **Raster.** 128 clocks a line, 320 lines, 50 Hz. A line is 48 bytes of six dots; the other 16 bytes are a program's own.
- **Attributes.** The two high bits of each byte. On a television they dim the dots and make them blink, on RGB they are
  one of four colours (others on the 85-3), and the ColorACE makes eight from the bytes of two lines.
- **Memory.** A reset puts the ROM at 0 until the first write to the motherboard's 8255. The 85-2A and 85-3 have RAM under
  the ROM.
- **Ports.** &84 the motherboard's 8255, &88 the module's, &1C the 8251 (&F0 on the Alfas), &4C the joysticks' 8255, &5C
  the 8253, &6D the 256K board. A device answers at every address that its few decoded bits allow.
- **Tape.** A 1 is low then high, a 0 high then low, at 1200 baud. The 85-1 and Alfa read it through the 8251 with a
  recovered clock; the others time its edges on the 8251's DSR input.
- **Speaker.** Port C's three lowest bits: a level, and gates for tones of 1 and 4 kHz.

## 4. Firmware

Local only; ids, sizes and SHA-1s are in [firmware.md](firmware.md). The 85-2A's monitor and BASIC are required, the others
when their model is chosen.

## 5. Controls

Every key has its place and legends; EOL is Enter on the host, K0 to K11 are the function keys. Then two sticks, the
tape's buttons, `Reset` and `Power`. Three keyboards hold guesses: the Alfa's right-hand group has four keys whose contacts
aren't known, the place of the 85-3's Caps Lock isn't, and the MAŤO's rows follow its matrix, as no photograph was found.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `pmd85-2a` | |
| `basic_module` | sync | on | BASIC-G in the module socket |
| `ram_256k` | sync | off | 85-2A and 85-3 |
| `mato_rom` | sync | `basic` | |
| `joystick` | sync | on | |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `display` | cosmetic | 50, `tv` | |

## 7. Media

| Slot | Files | |
|---|---|---|
| Tape | `.ptp`, `.pmd`, `.02b`, `.wav`, `.csw` | |
| ROM module | `.rmm`, `.rom`, `.bin` | In BASIC's place: Pascal, MRS, Booter 2 start themselves; the chess program (`sach1`) with `JOB 000030000000` |
| Small ROM module | the same | Behind BASIC |

**To load a machine-code program,** be in the monitor (`basic_module` off on the 85-2 and later), type `MGLD xx` and EOL,
then press Play; `xx` is the number that the tape's first header has, mostly 00. It starts by itself, or with `JUMP aaaa`.
**From BASIC,** `LOAD xx`, Play, `RUN`.

**From the shelf** both are typed by themselves, with the number and type in the tape's first header, except where the
machine doesn't start in what loads it: machine code with `basic_module` on (switch it off, as BASIC has no command that
goes back to the monitor), BASIC programs on the 85-1 and the Alfas, and anything on the MAŤO.

Programs are for certain models. Manic Miner, Willy Walker, Pexeso and Bludiště are the 85-1's. Manic Miner calls
routines in the 85-1's monitor by their addresses, where the later monitors have other code, and stops there.

## 8. Checked with

| Program | Model, command | Result |
|---|---|---|
| Lemmings, 256K | 85-2A with `ram_256k`, `MGLD 00` | Loads whole, its first level plays; the second stick moves the cross once chosen in its settings |
| Lemmings | 85-2A, `MGLD 00` | The menu; loads its levels from the tape one by one |
| Willy Walker | 85-1, `MGLD 00` | Both parts load; the first room |
| Manic Miner, Bludiště | 85-1, `MGLD 00` | Start |
| Galaxia, Hlípa, Flappy, Karel, Pampuch, Město robotů | 85-2A, `MGLD 00` | Start |
| Galaxia, Karel | Alfa and Alfa 2, `MGLD 00` | Start. Hlípa shows only stripes there: not looked into |
| Black, from `hry1` | 85-2A, `LOAD 01`, `RUN` | Its board |
| Fred, Penetrator, Saboter | 85-2A, `MGLD 03` | Start |
| DAT PMD | `MGLD 00`, `JUMP 0000` | Starts |
| Pascal 1.02A and 2.2A, MRS, Booter 2, `sach1` | modules, 85-2A | Start |
| Wurmi, Kli2, PMD 32's and `demo0` | small modules, 85-1 | Fitted; how they are started wasn't found out |
| Pexeso | 85-1, `MGLD 00` | Starts. It adds up the monitor's bytes and resets any other model, by design |

A tape loads the same bytes accelerated and in real time. Speed: about 33 times real time in a release build. The sound of
2,087 frames lasts 41.74 seconds.

Tests: `[pmd85]` (`src/cores/pmd85/tests/`): every model starts and BASIC answers, the memory's turns, tapes at both
speeds, games, modules, states and replay.

## 9. Not done

- **The PMD 32 disk unit** (no disk images here) and the ROM disk unit.
- **The IMS-2 bus, the MIF 85 sound board, the MEGA module and the Mouse 602.** They answer at &7C, &EC to &EF and &6F.
- **The unknown keys** of section 5, and the start of the small modules.

## 10. References

- MAME `src/mame/tesla/pmd85.cpp`, `pmd85_m.cpp` (BSD-3-Clause): memory, wiring, keyboards, firmware set.
- GPMD85Emulator (MIT): displays, ports, tape signals, the 256K board.

No code was taken from either.

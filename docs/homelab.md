# HomeLab and BraiLab

Core id `homelab`: the computers that József and Endre Lukács designed for Hungary's hobbyists to build at home, from
1982, and the BraiLab, a HomeLab that speaks, for blind people.

## 1. Status

Written (2026-12-24); not built yet. What is to be checked is in [eastb-progress.md](eastb-progress.md).
- **Processor.** A Z80, at 4 MHz in the HomeLab 2 and at 3 MHz in the others.
- **Picture.** The HomeLab 2's 40x25 characters or 320x200 dots, made by the processor; the others' 64x32 characters. Black
  and white.
- **Sound.** The speaker, and the BraiLab's MEA 8000 speech chip.
- **Cassette.** `.htp` files as the machine's own signal, WAV, CSW, and recording.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, tape panel.

## 2. The machines

| `model` | Year | |
|---|---|---|
| `homelab2` | 1982 | HomeLab 2. The Aircomp-16, which was sold ready-made, has the same ROMs byte for byte |
| `homelab3` | 1983 | HomeLab 3 |
| `homelab4` | 1984 | HomeLab 4, another ROM in the same hardware. The one that is chosen to begin with |
| `brailab4` | 1985 | BraiLab 4: the speech chip, and 4K more of ROM that reads out what is written |

The BraiLab Plus is left out. It is another machine, with disks and CP/M, and only its ROM is known.

## 3. The hardware as emulated

### HomeLab 2

- **The picture is made by the processor's fetches.** 50 times a second the picture's counter raises the NMI. The ROM's
  routine jumps to E001h and "runs" the screen: at each fetch the hardware shows the byte there, a character of the 1K at C000h or
  dots of the RAM at 6000h, and gives the processor `LD A,A`. At the fortieth it gives `RST 38` (text) or `RST 30`
  (dots), which take the processor back to the ROM for the next line.
- **Switches by address.** A write to 3F3Fh turns the picture on, in text, and answers the NMI; one to 3E3Fh turns it off, which
  the ROM does for tapes and sound; one to 3939h changes to dots.
- **Speaker and tape output.** A write to 3C00h gives a short pulse. How long is not known: 10 µs here.
- **The frame** is 80,000 cycles, 50 Hz. The picture's place in it is an estimate.

### HomeLab 3 and 4, BraiLab

- **Two banks.** `OUT (7Fh)` gives RAM from 4000h to FFFFh, `OUT (FFh)` puts the keyboard at E800h, the screen at F800h and
  the BraiLab's fifth ROM at D000h in its place.
- **The picture** is drawn by logic: 512 dots at 12 MHz in a line of 192 cycles, 312 lines. The keyboard's third line says when none
  of its 256 lines is being drawn.
- **Speaker and tape output.** Address line 7 of the last look at the keyboard's addresses.
- **Speech.** The MEA 8000 at ports F8h (data) and F9h (command and status).
- **Characters.** The ROMs decode each model's keys differently: the cursor keys and `;` are not on the same contacts.
  Where MAME's driver has them the other way round, the ROM is followed.

## 4. Firmware

All local only; the SHA-1s are in [firmware.md](firmware.md). The HomeLab 2's monitor ROM is optional. Four more character ROMs were
found in owners' machines; some programs need one of them, and TOSEC's names say so ("[req CHAR1]").

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `homelab4` | |
| `ram` | sync | 16K in the HomeLab 2, all of it (48K) in the others | |
| `characters` | sync | `standard` | the model's ROM, or one of the four others |
| `accelerate` | sync | on | the ROM's waits are cut short while a tape plays |
| `colour` | cosmetic | `white` | the monitor's phosphor |
| `volume`, `speech_volume`, `tape_volume` | cosmetic | 50, 100, 0 | |

## 6. Media

| Slot | Files |
|---|---|
| Tape | `.htp`, `.wav`, `.csw` |

- **BASIC**: `LOAD`, Enter and Play; then `RUN`.
- **Machine code**: the same `LOAD`; then `CALL $5000` with the address. TOSEC has it in the file's name
  ("[CALL $5000]"), and Vitrine takes it from there; without one it calls the address the file was loaded to.

## 7. Checked with

A test ROM of our own for the HomeLab 2 and one for the others (`tests/roms/homelab`).

## 8. Not done

- The printer, the BraiLab's disks and the BraiLab Plus.
- **The launcher's card**: Wikimedia Commons has no photograph of any of them.
- The keys' places on the on-screen keyboard are a typewriter's: owners built their own cases.

## 9. References

- MAME `src/mame/homelab/homelab.cpp` (BSD-3-Clause, linuxforum5, Miodrag Milanovic, Robbbert): facts. `src/devices/sound/mea8000.cpp`
  (BSD-3-Clause, Antoine Mine): ported.

# Powertran Cortex

Core id `cortex`: the Powertran Cortex, a 16-bit kit published in *Electronics Today International* from November 1982,
designed by three engineers of Texas Instruments around TI's own chips.

## 1. Status

Built (2026-12-23):
- **Picture.** The TMS9929A's modes and sprites, with its border.
- **Disks.** The TMS9909 and TMS9911 with two 5.25-inch drives: CDOS and MDEX.
- **Tape.** WAV and CSW, recording and loading.
- **BASIC or Forth** in ROM, the bell, the keyboard with an on-screen one, a Centronics printer.
- **Services.** Memory domains, registers, TMS9995 disassembler, tracer and hooks, drive lights, tape panel.

## 2. The hardware as emulated

- **Processor.** A TMS9995 at 12 MHz with its own 256 bytes of memory.
- **Memory.** 24K of ROM over RAM, which writes always reach and a program can bring to the front; 28K more RAM; the
  devices from &F100.
- **Serial I/O bus.** The keyboard's code and the controls, a TMS9902 for the RS232 port, another for the cassette, the
  TMS9911 that moves the disks' data, the Centronics port.
- **Tape.** The TMS9902's bits as two tones; its request-to-send line is the motor's relay.
- **Boot density.** A switch on the disk board (`boot_density`).

## 3. Firmware

Local only. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `rom` | sync | `basic` | Or `forth` |
| `boot_density` | sync | `double` | |
| `volume`, `tape_volume` | cosmetic | 60, 20 | |
| `palette` | cosmetic | measured | Or the data sheet's |

## 5. Media

| Slot | Files |
|---|---|
| Drive 0, Drive 1 | `.dsk`, the images of powertrancortex.com |
| Tape | `.wav`, `.csw` |

- **CDOS disks**: `BOOT`. Then `LOAD 0,"NAME"` loads a BASIC program from drive 0.
- **MDEX disks**: put in *MDEX Boot Loader* and type `BOOT`; put in *MDEX40 System* when it asks and press D. `DIR` lists
  the files, and a program is started by its name.
- **Tape**: `LOAD`, Enter, Y when it asks for the recorder, Play, then `RUN`. `SAVE "NAME"` asks whether the program should
  run by itself, and for the recorder.

## 6. Checked with

| | Result |
|---|---|
| CDOS 1.20 | Boots; its release notes, and `CONFIG` in drive 0's directory, run |
| MDEX40 | Boots by the loader; `DIR` |
| fig-Forth | Starts |
| CDOS 2.00 | Doesn't boot, as is right: it is for a TMS2797 board |

Tests: `[cortex]` (`src/cores/cortex/tests/`), `[cortexdsk]` for the images.

## 7. Not done

- **The V9938 board**, which CDOS80 and MDEX80 need, and the TMS2797 board.
- **The memory mapper** (a TIM99610), the E-bus.
- **The PSI Comp 80** named beside it in the list of machines is another machine.
- **A model card**: no free photograph was found.

## 8. References

- *Electronics Today International*, November 1982 to January 1983: the circuits.
- powertrancortex.com: the ROM's source, the disks, TI's data manuals.
- MAME `src/mame/skeleton/cortex.cpp` (BSD-3-Clause, Robbbert): the keyboard's contacts.

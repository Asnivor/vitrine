# Signetics Instructor 50

Core id `instructor50`: Signetics' teaching computer for its 2650, 1978.

## 1. Status

- **The machine.** The 2650 at 895 kHz, the USE monitor, eight digits, the keypad, eight switches and eight lights on the user's
  port, the FLAG and RUN lights.
- **Programs.** Files straight into memory; cassettes through USE.

The picture is the board, drawn by `src/cores/boards`: its digits are as bright as the time the program lights them for, and
its keys can be clicked. The memory domain `Display` holds what each place shows, from the left.

## 2. The hardware as emulated

- **Memory.** 512 bytes as sold (`ram` gives 4K at first, so that programs fit), 128 more for the monitor at 1780.
- **The user's port** is where its selector puts it: port 07, the data port, or memory 0FFF.
- **MON, breakpoints and STEP** put a branch to the monitor on the bus. A breakpoint is a WRTC in the user's program; a step is a write to
  port FB, one instruction before the next entry.
- **Interrupts** come from the INT key or 60 times a second from the mains, to address 7, or through it with INDIRECT on.

## 3. Controls

Host keys: 0 to 9 and A to F; RUN G, STEP S, REG R, MEM M, ENT/NXT Enter, BKPT K, WCAS W, RCAS L, SENS U, INT I, MON Insert, RST Backspace. The
switches have no keys: click them.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `ram` | sync | 4K | 512 bytes, 28K |
| `port` | sync | extended port 07 | data port, memory 0FFF |
| `interrupt` | sync | the INT key | the mains |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.pgm` `.hex` `.txt` `.bin` | RUN |
| Tape | `.wav` `.csw` | RCAS, a file number, ENT/NXT, then Play |

Raw bytes go to 0000. The machine has no loudspeaker.

## 6. Firmware

All local only: no permission to redistribute them has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 7. Checked with

Tests `[instructor50]`: keying in, running, steps, the switches and lights in each place, interrupts, files, states and replay. Our own
test ROM: `tests/roms/instructor50`.

## 8. Open items

In the issue tracker, under [`core: instructor50`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+instructor50%22).

## 9. References

- Signetics' Instructor 50 Users' Guide; the 2650's data sheet. MAME `src/mame/signetics/instruct.cpp` (BSD-3-Clause, Robbbert) was
  read, with its notice.

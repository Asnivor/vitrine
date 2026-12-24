# COSMAC VIP

Core id `vip`: RCA's COSMAC VIP, the board CHIP-8 was written for.

## 1. Status

- **Models.** The VP-711 of 1977 in its case, and the bare VP-111 of 1978.
- **Picture and sound.** The CDP1861's 64 x 32, 64 or 128 dots with the border of an NTSC television; the speaker's tone.
- **Boards.** VP-590 colour with two more keypads, VP-595 and VP-550 sound, VP-700 Tiny BASIC, VP-601 keyboard, VP-580
  second keypad, up to 32K.
- **Programs.** CHIP-8, CHIP-8X and machine code straight into memory; cassettes, with loads accelerated.
- **Services.** Memory domains with the system bus, registers, disassembler, tracer, execution hooks, the on-screen keyboard and the
tape panel.

## 2. The hardware as emulated

- **Clock.** 3.52128 MHz halved: 1.76064 MHz, eight clocks a machine cycle, fourteen cycles a line and 262 lines, 60 Hz.
- **Picture.** The CDP1861 takes eight bytes a line from the CPU by DMA and asks for an interrupt two lines before the
  display. EF1 marks the four lines before the display and its last four.
- **Memory.** RAM from 0, 512 bytes of ROM from 8000 up. After a reset the ROM answers everywhere until OUT 4.
- **Keypad.** OUT 2 chooses a key and EF3 tells whether it is down; EF4 has the second keypad.
- **Colour.** Three bits for every 8 x 4 dots, or every byte; OUT 5 steps the background from blue to black, green and
  red.
- **Sound.** Q is the speaker's tone. The VP-595's comes from a CDP1863 set by OUT 3; the VP-550 has two with volumes and
  octaves, and a 50 Hz interrupt. A sound board mutes the speaker.
- **Power-on memory** is all zeros.

## 3. Controls

The keypad is on 1 2 3 4, Q W E R, A S D F and Z X C V, in the place each key has; the names are the hexadecimal digits.
`Reset` is the RUN switch put down and up again. The operating system starts when C is held as RUN goes up.
Switched on with nothing in the program slot (and no VP-700), the machine starts as if C were held, for memory without a
program stops the CPU at once.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `vp-711` | The VP-111 has no expansion socket |
| `ram` | sync | 4K | 1K, 2K, 4K, 32K |
| `colour`, `sound`, `basic`, `keyboard` | sync | off, speaker, off, keypad | The boards |
| `accelerate` | sync | on | Shortens the loader's waiting loops; the memory loaded is the same |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.ch8`, `.c8`, `.c8x`, `.hex`, `.ram`, `.bin` | By itself: the interpreter goes in under a CHIP-8 program |
| Tape | `.wav`, `.csw` | Hold C and reset; 4 hexadecimal digits of the address, B, the number of pages, Play |

## 6. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

CHIP-8 programs need the interpreter (`chip8`), and `.c8x` ones CHIP-8X's (`chip8x`).

## 7. Checked with

Tests `[vip]` (`src/cores/vip/tests/`), with the firmware: the operating system's four commands, CHIP-8 programs, Space
Invaders played from the keypad, both keypads, the colour board and backgrounds, each sound board's pitch, Tiny BASIC,
RCA's Floating Point BASIC, a tape saved and loaded in both speeds with the same memory, states and replay.

## 8. Not done

- The VP-620 and VP-585 keypad interfaces, the VP-575 expansion board and the VP-560/565/570 memory boards as such; the
  memory setting covers the last.
- Super-CHIP and CHIP-48 programs: they are for other machines.
- Two recordings of the time hold RCA's loader for Floating Point BASIC. `bootstrap.wav` doesn't decode cleanly (230 of
  240 bytes); `vipgendsthpall.wav` reads through the operating system, but its first bytes are damaged. Neither is a
  program to run.

## 9. References

- RCA's VIP Instruction Manual (VIP-311) and the boards' manuals; the CDP1802, CDP1861, CDP1862 and CDP1863 datasheets.
- MAME `src/mame/rca/vip.cpp`, `src/devices/bus/vip` (BSD-3-Clause, Curt Coder). No code was taken.

# Pecom 32 and Pecom 64

Core id `pecom`: Elektronska Industrija Niš's Pecom 32 (1985) and Pecom 64 (1987), made for homes and schools in
Yugoslavia.

## 1. Status

- **Models.** Both, the 64 with ROM version 1 or 4.
- **Picture and sound.** The CDP1869 and CDP1870: 40 x 24 characters whose shapes are in RAM, a tone and noise.
- **Programs.** `.pecom` files and cassettes, accelerated.
- **Services.** Memory domains with the system bus, registers, disassembler, tracer, execution hooks, the on-screen keyboard and the
tape panel.

## 2. The hardware as emulated

- **Clock.** 2.813 MHz, 312 lines, 50.09 Hz.
- **Memory.** 32K of RAM from 0; the ROM from 8000, 16K on the 32 and 32K on the 64. After a reset the ROM is at 0 until
  OUT 1. OUT 1's bit 1 puts the video system's memories over F000 to FFFF.
- **Refresh.** Once OUT 1 has been used, a DMA cycle follows every instruction. MAME has 5.626 MHz and refresh only during
  the display. The machine's own cassettes, recorded on real ones, load byte for byte at 2.813 MHz with a refresh after
  each instruction; Emma 02's description has the same clock.
- **Keyboard.** INP 3 reads two keys, chosen by the low six bits of the address: 26 lines from 0A. CTRL, SHIFT, CAPS and
  BREAK are on the flags EF1 to EF4. CAPS LOCK stays down until pressed again; up gives capitals.
- **Cassette in.** EF2 is low while the recorded output was high. The loader times that half of each wave. The tape of the
  time loads either way round, a tape saved here only this way.
- **Typing fast.** A key that is down while BASIC still works on the line just entered can come out with CTRL: EF1 has
  both CTRL and the predisplay signal, and the ROM reads it at any time then. A third of a second's wait avoids it.
- **Addresses C000 to FFFF on the Pecom 32** read FF here. Emma 02's description has RAM there, which no program in hand
  needs.

## 3. Controls

The rows are those of the machine. Letters, digits and signs are on their own keys where a PC has them: `:` on ', RETURN
Enter, LINE FEED Home, BREAK End, DEL Backspace, CTRL Left Ctrl.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `pecom64` | |
| `rom` | sync | 4 | The Pecom 64's: 1 or 4 |
| `accelerate` | sync | on | Shortens the loader's waiting loops; the memory loaded is the same |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.pecom`, `.hex` | `RUN` |
| Tape | `.wav`, `.csw` | `PLOAD`, Play, then `RUN`. `PSAVE` takes most of a minute, with two leaders of eighteen seconds |

## 6. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 7. Checked with

Tests `[pecom]`: BASIC on both models and both ROMs, CAPS, program files, a tape of 1987 (Sam Svoj Kompozitor) in both
speeds against the same program as a file, a program saved and loaded back, the colours `COLOR` gives, the pitch of
`TONE`, states and replay.

Looked at: the character set of the three ROMs (Ž, code 5F, is blank in all of them, so programs show a gap for it); the
nineteen `.pecom` files in hand; TOSEC's seven tapes, of which six load and run. Suvi Ajnc's ends in `PARITY BAD` in both
speeds, so the recording is taken to be damaged; the same program runs as a file.

## 8. Open items

In the issue tracker, under [`core: pecom`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+pecom%22).

## 9. References

- MAME `src/mame/sfrj/pecom.cpp` (BSD-3-Clause, Miodrag Milanovic). No code was taken.
- The Emma 02 emulator's machine descriptions, for facts. Its source was not read.

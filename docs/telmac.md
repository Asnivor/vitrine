# Telmac 1800, Telmac 2000 and Oscom Nano

Core id `telmac`: Finnish kits of the CDP1802, relatives of the [COSMAC VIP](vip.md). The later Telmac TMC-600 is another
machine: [tmc600.md](tmc600.md).

## 1. Status

- **Models.** Telmac 1800 (1977), Telmac 2000 (1980) and Oscom Nano (1980).
- **Picture and sound.** The CDP1861's NTSC picture, or the CDP1864's PAL one with the 2000's colours, backgrounds and
  tones.
- **Programs.** CHIP-8 and machine code straight into memory; cassettes, accelerated.
- **Services.** Memory domains with the system bus, registers, disassembler, tracer, execution hooks, the on-screen keyboard and the
tape panel.

## 2. The hardware as emulated

| | Telmac 1800 | Telmac 2000 | Oscom Nano |
|---|---|---|---|
| Video | CDP1861 | CDP1864 | CDP1864, no colour memory |
| Memory | 2K or 4K | 4K, 16K or 32K, and 512 bytes of colour | 4K |
| Keys | 64 | 64 | 16, MONITOR and RUN |

- **Memory.** RAM from 0 and 512 bytes of ROM from 8000; the ROM answers everywhere from a reset until OUT 4.
- **Keys.** OUT 2 chooses one and EF3 tells whether it is down.
- **Colour (2000).** OUT 4's bit 0 puts the colour memory over the ROM, for writing only. A clear bit is a colour on. OUT
  1 steps the background.
- **Tone.** OUT 4 sets the CDP1864's divider; Q lets it sound.

### Guesses

- No dump of the Telmac 1800's own ROM was found: the 2000's, which does the same work, is used for it.
- Which bit chooses the half of the Nano's pad: here bit 3 of OUT 2 alone. MAME gives each half an enable of its own, bits
  3 and 4. The monitor and CHIP-8 leave both low for 0 to 7, and would then take a key from 8 to F for the one eight
  lower, the monitor about one time in four.
- The keyboards were sold apart and fitted by the builder. The rows on the screen are a typewriter's; the codes of the
  keys are MAME's.

## 3. Controls

Letters and digits are on the same keys of the PC. The monitor reads the hexadecimal digits. On the Nano the pad is on 1
2 3 4, Q W E R, A S D F and Z X C V.

The monitor starts when C is held as a reset ends, and on the Nano by MONITOR; RUN is `Reset`. Switched on without a
program, all three start in the monitor, for empty memory stops the CPU at once.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `telmac2000` | |
| `ram` | sync | 4K | By model |
| `accelerate` | sync | on | Shortens the loader's waiting loops; the memory loaded is the same |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.ch8`, `.c8`, `.hex`, `.ram`, `.bin` | By itself |
| Tape | `.wav`, `.csw` | From the monitor, as on the VIP |

On the Telmac 2000 and the Nano CHIP-8's picture is the upper part of the 192 lines; what follows it in memory shows
below on the 2000.

## 6. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 7. Checked with

Tests `[telmac]`: each monitor, CHIP-8 programs on all three, the 2000's colour memory and backgrounds, its tone, a tape
saved and loaded in both speeds with the same memory, states and replay.

## 8. Open items

In the issue tracker, under [`core: telmac`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+telmac%22).

## 9. References

- MAME `src/mame/telercas/tmc1800.cpp` (BSD-3-Clause, Curt Coder). No code was taken.
- The CDP1861 and CDP1864 datasheets.

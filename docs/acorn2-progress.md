<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Risc PC and Acorn System: progress

A working note for picking the job up again. It goes when the job is done.

## Decisions

- **The Risc PC and the A7000 are a core of their own, `riscpc`.** IOMD, VIDC20 and the 32-bit ARMs share nothing
  with MEMC, VIDC1 and IOC but their purpose, so models in `archimedes` would have been a second machine behind an
  `if`, with new state in every Archimedes save. The core uses the Archimedes core's CMOS clock and its floppy
  drive (the Super I/O form).
- The processor is `devices/cpu/arm/arm32.*`, beside the ARM2 and ARM3 and not a change to them.
- The caches keep tags only. The A7000+'s FPA is not there, so RISC OS uses its own floating-point emulator.
- No StrongARM: a 200 MHz processor is too much for an interpreter at real speed.

## State

- `riscpc`: written; first build wanted.
- `acornsys`: next.

## Paused, 2026-12-24: the test ROMs are half done

- `merge/night` (b6ad24c) is merged, and compared line by line: nothing lost. Nothing on the branch has been compiled or run yet.
- `tests/roms/acornsys`: sources, the three `.bin` files and `test.json` (five cases, no digests) are written and assembled, never run.
- `tools/testrom/cpu_arm.py`: written, never used; its encodings are to be checked against known opcodes.
- `tests/roms/riscpc/riscpc.asm`: a first draft, never assembled. It has no `.bin` or `test.json` yet, so `[testrom][allcores]` fails for `riscpc`.
- `load_rom` in `src/cores/riscpc/riscpc.cpp` still wants chips of the full size. It is to take a smaller power of two too, because the ROM is 16K in two halves (sets 350, 360 and 371, `.0` and `.1`).
- Then: `cpu_arm.py` in `tests/roms/README.md`, the ROMs in `docs/acornsys.md` and `docs/riscpc.md`, the machines' rows in `docs/media-library.md`, and the BUILD line with `[testrom]`.

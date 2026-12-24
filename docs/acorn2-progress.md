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

## Next, 2026-12-24

- `merge/night` (9f05648) is merged and compared line by line. Nothing on the branch has been compiled or run yet.
- Both cores' test ROMs are written, with `test.json` and without digests: `[testrom][golden]` fails until
  `vitrine-cli test-rom tests/roms/<core> --pictures <dir>` has been looked at and `--update` run.
- `tests/media/starts.txt`: the five "open" and "by its contents" lines are to be tried with real files.
- `docs/remaining-machines.md` still lists both: take them out once they are seen to run.

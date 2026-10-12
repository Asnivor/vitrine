# Z80

A T-state-stepped Zilog Z80, used by the ZX Spectrum core (and later the Amstrad CPC).

## Origin

A port of BizHawk's `Z80AOpt` (`src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/`), the version the
Spectrum and CPC cores use, with its accuracy fixes: the Q register (SCF/CCF X and Y flags), MEMPTR,
the block-instruction repeat flags, HALT's refresh and interrupt sampling, EI/DI timing, IM 0 at reset,
`LD A,I/R` P/V on interrupt, and the decremented B on the bus for OUTI/OUTD/OTIR/OTDR.
Licence: MIT (BizHawk team) for the original, GPL-3.0-or-later for the changes.

- `z80.h`: the class template, written by hand: micro-op and register constants, state, reset,
  interrupt lines and savestates.
- `z80_*.inl`: the instruction tables, operations and the per-T-state executor, converted
  mechanically from the C# by `tools/porting/convert_z80.py` and included inside the class body.
  The names and structure are BizHawk's on purpose. To carry an upstream fix across, re-run the
  converter and review the diff rather than editing these files by hand.

## Use

`Z80<Link>` calls the machine's bus directly through `Link` (no virtual calls); see the comment in
`z80.h` for what `Link` provides. Each `ExecuteOne()` is one T-state. `BUSRQ` and `MEMRQ` hold the
address-bus high byte (or an I/O marker `BIO*`/`WIO*`) for every cycle of the current instruction,
which is what a machine uses to apply memory and I/O contention.

## Tests (`tests/`)

- `z80_fuse_tests.cpp`: all 1335 cases of the FUSE instruction suite (`tests/fuse/`, from the Fuse
  emulator, GPL-2.0-or-later): final registers, memory, and the block-output port writes.
- `z80_exerciser_tests.cpp`: zexdoc, zexall and Patrik Rak's z80test (z80doc, z80full, z80flags,
  z80ccf, z80memptr), run on the bare CPU from their Spectrum tapes with RST 10 captured. Hidden,
  because they take minutes each: `vitrine_tests "[z80-exerciser]"` in a Release build, with the
  tapes in `tests/data/local/z80tests/` (not committed) or `VITRINE_Z80TESTS`.

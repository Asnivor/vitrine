<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8086 and 8088

`I8086<Link>` and `I8088<Link>` are one class template, `I808x<Link, kWordBus>`, over the machine's bus: no virtual calls.
It is accurate to the clock, on every pin the test suites record.

- `i8086.h`: the class, its state and the `Link` interface (documented at the top of the file).
- `i8086_bus.inl`: the bus interface unit: T1-T4, Tw and Ti, the prefetch queue and when it is refilled, the EU's
  requests, HOLD, savestates.
- `i8086_execute.inl`: the loader (when opcodes and interrupts are taken), the ALU and every instruction.

`step()` runs one instruction and returns at its boundary. A repeated string instruction returns after each turn, and HLT
and WAIT after each clock or poll, so a machine is never kept waiting inside a step. A state can be saved between any two.

## Where it comes from

- **XTCE-Blue** (`github.com/dbalsom/XTCE-Blue`, commit 8b6cb28, MIT, Andrew Jenner and Daniel Balsom), file
  `src/core/generated_808X/GeneratedCpu.h`: the BIU's rules, when the loader takes opcodes and interrupts, and what the ALU
  does to the flags Intel leaves undefined. The licence is in `licenses/XTCE-Blue-MIT.txt`.
- **Andrew Jenner's disassembly of the 8086's microcode** (reenigne.org, 2020): what the EU does in each clock. XTCE-Blue
  interprets the microcode; here every routine is written out in C++, one `next_clock()` a line, and there is no microcode
  image in the repository. The comments give the line numbers.
- Ken Shirriff's articles on the 8086's die (righto.com), for the interrupt, prefetch and HLT circuits.

## Behaviour worth knowing

- The undocumented opcodes work: 60-6F are 70-7F, C0/C1/C8/C9 are C2/C3/CA/CB, F1 is LOCK, 0F is POP CS, D6 is SALC, and
  the shift group's /6 is SETMO. LEA, LES and LDS of a register use the last address.
- REP before MUL or DIV negates the result, as on the chip: the microcode uses one flag for both.
- An interrupted REP goes back over one prefix only, so `REP ES: MOVSB` loses its REP. WAIT loses its prefixes too.
- POP or MOV to any segment register holds off every interrupt for one instruction. (The first 8088 steppings don't
  do this. They are not modelled.)
- A step with HOLD high carries on until the EU needs the bus; it waits inside `next_clock()`, so the machine must release
  HOLD from `Link::tick()`.
- Not modelled: the RQ/GT protocol's own clocks (HOLD stands for both), and BHE# after an abandoned fetch, while ALE is low.

## Tests

- `tests/i8086_sst_tests.cpp`: SingleStepTests' 8088 v2 (3,007,000 tests) and 8086 v2 (2,077,296, with interrupts
  at every clock, HLT, WAIT and undefined opcodes). **All pass**: registers, flags with the undefined ones, memory, and
  T-state, ALE, S2:S0, S4:S3, LOCK#, BHE#, address, data and queue status in every clock. A sample runs by default;
  `vitrine_tests "[x86-full]"` runs everything.
- `tests/i8086_tests.cpp`: what the recordings lack: reset, wait states, HOLD, whole interrupts, savestates.

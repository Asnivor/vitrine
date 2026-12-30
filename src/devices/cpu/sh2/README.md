<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hitachi SH7604 (SH-2)

`Sh7604<Link>` in sh7604.h is the processor that Sega's 32X and Saturn have twice each: an SH-2 with 4K of cache, two
channels of DMA, a divider, a free-running timer, a watchdog and a serial line. The Link has the memory outside; the
comment above the class lists its functions.

| File | What is in it |
|---|---|
| `sh_program.h` | the instructions, for the SH-2 and the SH-1 (`../sh1`) |
| `sh7604.h`, `sh7604.inl` | what the chip has round them: interrupts, exceptions, DMA, the registers inside |
| `sh_disassembler.h`, `sh_disassembler.cpp` | the listing, for both |
| `sh2_cache.h` | the cache |
| `sh2_units.h`, `sh2_units.cpp` | the divider, the two timers, the serial line |

What the parts do comes from Hitachi's "SH7604 Hardware Manual" and "SH-1/SH-2 Programming Manual", and from two
emulators that were tested against consoles: jgenesis @ 0c8b052428 `cpu/sh2-emu` (GPL-3.0; which line the cache
replaces, what a purge does, sums with their limits) and ares @ 620acad1fa `ares/component/processor/sh2` (ISC).

## Time

Each instruction takes a clock, and more where the manual says so: jumps, `mac`, `rte`, `trapa`, changes to a byte in
memory. Beyond that:

- What an instruction loads is there a clock later. The next one waits if it wants it.
- An access to memory from the second half of a long word meets the next fetch and costs a clock.
- A product is ready two or four clocks later; whoever reads it sooner waits, and so does the next but one product.
- A write goes on beside the program until the next access outside.
- The divider takes 39 clocks beside the program.
- DMA has its own time on the bus. In a burst the program waits at its next access outside; otherwise they take turns.

An access outside takes as long as the Link says.

## Programs that wait

A game's processors spend most of their time in loops of a few instructions that wait for something. A machine can call
`look_for_waiting(true)`. Then a loop is set aside, and nothing of it is executed, if a round

- reads only registers, the cache and the free timer's flags, and writes nothing;
- ends with the registers as it began, but for one that it only adds to, or that `dt` counts down in a delay.

`waits()` says so. The machine then calls `wait_until()` in place of `step()`: the time goes to where an instruction would
have ended. An interrupt, a unit inside that is due, a capture and the delay's end bring the program back by themselves.
Before anyone looks at the registers the machine calls `wake()`. The tests run such programs both ways and compare the
clock at each stop. A debugger that wants each instruction has to switch it off.

## The cache's control register

It has eight bits, and reads the same in both bytes of a word. A word that is written sets it with its lower byte:
Sega's SGL library empties the cache of the Saturn's second processor that way before each piece of work.

`step()` does one instruction, with the one after a jump. The instruction after `ldc`, `sts` and the like comes before
any interrupt, as on the chip.

`raise_nmi()` is the line that nothing can mask; the Saturn's manager pulls it for its reset button.

## Open

- The breakpoint unit only keeps its registers. The watchdog can't reset the processor.
- The serial line works by whole bytes.
- A cache that is switched to two ways keeps the lines that it had.
- An instruction whose value lies near it (`mov.l @(disp,pc)`) counts from the jump's target if it follows a jump, as on
  the chip.
- The 32X shows neither of them in the debugger. `cores/shared/sh_debug.h` is ready for it; the Saturn shows its first.

Tests: `tests/sh7604_tests.cpp`, and `tests/roms/megadrive/mega32x.asm`, which has two of them at work.

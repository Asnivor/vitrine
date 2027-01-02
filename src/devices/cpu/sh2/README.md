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
- DMA has its own time on the bus. In a burst the program waits at its next access outside, or to the DMA, the
  divider or the bus control, which are on the same bus inside; otherwise they take turns.

- `TAS` tells the Link, if it has `sh2_lock`, that the bus stays this processor's until it has written.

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

## The recompiler

`Sh7604Recompiler` (`sh7604_recompiler.*`) shares the interpreter's state and leaves the same after each instruction, to the
clock. The rules are those of `docs/recompiler.md`; this is what the SH-2 adds.

- Code is made from lines of the emulated cache, for the address and the words, whichever way they are in.
  `Sh2Cache` keeps the number of each line's code while that is known (`codes_`); whatever changes a line sets its entry to 0. Programs in the cache's own memory (C0000000h), where the 32X's games
  keep their inner loops, are made from its lines in the same way. A program outside both is the interpreter's.
- The interpreter fetches a long word at a time, and that marks the line as the last one used, which decides what the cache
  throws out later. The blocks do so where it makes a difference: at a line's beginning, and after an access to data.
- Late loads, the fetch that an access to memory meets, and the multiplier's time are known when the code is made, or are
  added by it.
- Reads from the cache and from its memory are done in the code. All others are the interpreter's `read()` and `write()`, but
  for writes that the Link can do at once (`sh2_write_soon`).
  For any other write the state is complete, because it may stop the processor or raise its NMI.
- Two processors that run the same programs can share their code: the second recompiler is given the first one.
- A block goes on after an access only if nothing has happened. If only the limit is close, a careful block takes over: it
  looks at the time before each instruction.
- MAC, TAS, the byte operations by GBR and what changes SR are the interpreter's, one at a time.
- A jump back that no write came before goes to `look_at_loop()`, as in the interpreter, so that waiting is still noticed.

The tests run made-up programs both ways and compare the whole state and the clock of each access on the bus.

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

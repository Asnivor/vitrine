<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HuC6280

The PC Engine CPU. Written from Hudson's HuC6280 CMOS 8-bit Microprocessor Software
and Hardware Manuals. The opcode table serves both the sequencer and disassembler.
The bus sees physical addresses, plus a separate output for the ST0/1/2 strobes.
The host maps timer and IRQ registers, sets request bits and advances peripherals
by the master clocks passed to advance(). The timer advances inside the CPU.

Call step() at instruction boundaries. Save the registers, MPRs and latch, speed
divider, IRQ inputs, masks and sample, timer enable, prescaler, counter and reload.
Hosts implementing frame_complete() may yield between bytes of a block move.
Save block opcode, source, destination, length and alternating direction too.
Interrupts still wait for the final byte and register restores.

## Timing choices

* Hardware manual HB-20 gives the timer a separate divide by 3072. Stopping resets
  its prescaler. Writing the reload value alone leaves the current interval intact.
* The software manual adds three cycles for T-mode ADC, AND, EOR and ORA. The
  immediate path in ares component/processor/huc6280/instructions.cpp appears to
  add two. We use three. The location of the extra idle cycle is unverified.
* Interrupt sampling and speed changes follow ares's lastCycle and CSL/CSH timing.
  The CPU models the console's maskable inputs. External NMI and a pin-level
  power-up sequence are outside this implementation.
* Reset clears unspecified MPRs for repeatability. TMA with several bits set uses
  ares's tentative AND behaviour. Reserved opcodes act as two-cycle NOPs.

Run vitrine_tests with the [huc6280] filter. The opcode matrix uses one fixed
operand pattern per encoding. Separate tests cover wrap, decimal arithmetic,
transfer mode, video waits, interrupts, block addressing and speed changes.

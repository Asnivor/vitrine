<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 1801VM1

The К1801ВМ1, the PDP-11 on one chip of the Elektronika BK (`src/cores/bk`), with its timer. `K1801Vm1<Link>` is a class
template over the machine's bus: no function pointers and no virtual calls per instruction.

## Where it comes from

Written for Vitrine. The facts come from:

- **1801BM1/cpu11** (github.com/1801BM1/cpu11, CC-BY 3.0): the description of the chip and a Verilog model of it that was
  recovered from the die. The model was read, and run, for facts; no code was taken.
- **Y. Zaltsman**, "Architecture and assembly language of the BK": measured times of instructions on a BK-0010-01.
- The BK's documents for what the machine sees of it: the console mode's trap through vector 4, the start address.

## How it is timed

Times are halves of the processor's clock. An instruction is a chain of microcode steps of 2, 3 or 5 clocks; bus cycles
run beside them, the next word is fetched while the last instruction computes, and a step waits only if it needs the bus
or the data. The machine says when a device answers (`read_reply`, `write_reply`), so the video controller's waits fall
where they do on the board.

## How it was checked

The Verilog model was translated by hand-written rules to JavaScript and run beside a prototype of this class on random
programs, comparing the time and address of every bus cycle, the registers and the memory. The last runs, after the last
corrections:

| Memory | Programs | Different |
|---|---|---|
| ROM (answers at once) | 3000 | 4 |
| the 1801VP1-037's RAM, 3 MHz | 1000 | 0 |
| the same, 4 MHz | 1000 | 0 |
| programs made to provoke the hidden carry, all memories | 8000 | 22 |

Those that differ and were looked at read the chip's own registers at 177700 to 177712, which the prototype didn't have
and this class has. The scripts aren't kept in the tree. Sixteen of the programs, with the model's bus cycles as
digests, are in the tests. All twenty kinds of instruction in Zaltsman's table give his numbers.

## Odd behaviour that is modelled

- **The hidden carry**: a conditional branch right after `MOVB x, Rn` or `MFPS Rn` sees C clear. Instructions that only
  move or test registers keep it hidden; any other brings it back.
- `MOV PC, Rn` and the other instructions with the counter as a register source fetch the next word again.
- SP and PC have moved before a read that fails.
- A byte write puts zeros on the other half of the bus.
- `HALT` and IRQ1 enter the console mode, which writes 177676 and 177674 and then takes a vector at 160002. In a machine
  without memory there it ends in a trap through 4.
- Bits 10 and 11 of the status, which only a vector of the console mode or START can set: with either, a bus error enters the
  console through 160002 instead of trapping through 4. Bit 10 also holds up all interrupts and the trace trap, bit 11 IRQ1.
  From the Verilog model's interrupt matrix; the DVK-1's ROM relies on it (`src/cores/dvk`).
- `MUL`, `DIV`, `ASH`, `ASHC` and all unknown codes trap through 10: this is the VM1A. A VM1G would have `MUL`; a VM2
  would share the disassembler and the way the bus is timed.

## The timer

`k1801vm1_timer.*`: registers 177706, 177710 and 177712, counting the clock divided by 128 and optionally 4 and 16 more.
The VM1A never asks for its interrupt.

## Tests

`tests/k1801vm1_tests.cpp`: the sixteen programs, Zaltsman's table, the hidden carry, traps, interrupts, WAIT, RESET, the
timer, a state round trip and the disassembler.

`tests/k1801vm1_factory_tests.cpp`: the Elektronika-60's factory test of the instructions, ROM 791401, all its parts and
the time they take. cpu11 has the ROM, which isn't free, so it is a local file.

Free PDP-11 test programs: cpu11 has `t401` and `t404`, the author's versions of 791401 and 791404, and `tve1` for the
timer, in source (CC-BY 3.0). They need MACRO-11 to assemble and haven't been run. 791404 needs the interrupts of
another computer's board.

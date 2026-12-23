<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 1801VM2

The К1801ВМ2, the PDP-11 on one chip that followed the 1801VM1 (`../k1801vm1/`, whose disassembler it shares): it has
MUL, DIV, ASH and ASHC, and a HALT mode with an address space, vectors and instructions of its own. The UKNC
(`src/cores/uknc`) has two.

## Where it comes from

The HALT mode, its instructions, the copies of PC and PSW and the order of the interrupts are derived from UKNCBTL's
`Processor.cpp` (LGPL-3.0-or-later, `licenses/LGPL-3.0.txt`). The times are measurements: photographs of test programs
running on UKNCs, in `github.com/nzeemin/ukncbtl-testbench`, folder `realhardware`.

## How it works

`K1801Vm2<Link>` runs a whole instruction at once, at the time it begins, and then lets the time it takes go by. The
machine is the `Link`: it answers reads and writes for either address space, says how long a bus cycle to an address
takes, and gives the interrupt requests. An instruction takes its measured time, or its bus cycles' if they are longer:
the measurements were made on the UKNC's central processor, whose memory never holds it up.

Times are in halves of a clock, because the photographs show halves.

## Checked by

- the factory's test ROM 791401, which runs all the PDP-11's instructions (a local file);
- tests of what the 1801VM2 adds, and of the measured times.

## Not exact

- RTS, RTI, JSR, MARK, the traps and a missing reply were not measured. Their times are UKNCBTL's, less what those are
  over for the instructions that were.
- Within an instruction, all bus cycles happen at its start.
- The floating point codes trap into the HALT mode, as on the chip; no program for them is supplied.

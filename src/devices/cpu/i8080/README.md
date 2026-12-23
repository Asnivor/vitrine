<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8080

The Intel 8080A of the Radio-86RK family (`src/cores/radio86rk`). `I8080<Link>` is a class template
over the machine's bus: no function pointers and no virtual calls per instruction.

## Where it comes from

Ported from **superzazu's 8080** (`github.com/superzazu/8080`, MIT, Copyright (c) 2018 Nicolas
Allemand; `i8080.c`, `i8080.h`): the opcode semantics, the T-state table (`kOpcodeCycles`) and the
undocumented opcodes. The licence text is in `licenses/superzazu-8080-MIT.txt` and the origin is
recorded in `THIRD-PARTY-NOTICES.md`.

Changed from the original: a C++ class template over `Link` (called directly), opcode fetches go
through `Link::fetch` while operands and data use `Link::read`/`write` (so the RAM-access debug hook
sees only data accesses), HOLD/HLDA and INTE lines, the interrupt's instruction supplied on the bus,
a 64-bit cycle counter (superzazu's `unsigned long` is 32 bits on Windows and 8080EXM exceeds it),
a parity table, savestates in Vitrine's archive, and a disassembler of its own.

- `i8080.h`: the CPU. `step()` runs one instruction (or the interrupt's vector instruction, or one
  idle step while `HLT`ed) and returns its T-states; `cycles` is the running total. Flag behaviour,
  including DAA, ANA's half-carry and the undocumented register NOPs, CB=JMP, D9=RET and DD/ED/FD=CALL,
  is superzazu's and passes its four exercisers.
- `i8080_disassembler.*`: Vitrine's own, Intel syntax (`MOV A, B`, `LXI H, 1234h`, `OUT 12h`, RST n).

## The bus (`Link`)

```cpp
std::uint8_t fetch(std::uint16_t address);           // opcode fetch
std::uint8_t read(std::uint16_t address);            // operand/data/stack reads
void write(std::uint16_t address, std::uint8_t value);
std::uint8_t input(std::uint8_t port);               // IN
void output(std::uint8_t port, std::uint8_t value);  // OUT
void instruction_start(std::uint16_t pc, bool interrupt); // before each instruction's fetch
std::uint8_t interrupt_acknowledge();                // optional: an INTA pulse, for a machine with an 8259
// optional, for a machine that decodes the status byte's STACK bit (the Vector-06C's RAM disk):
std::uint8_t read_stack(std::uint16_t address);
void write_stack(std::uint16_t address, std::uint8_t value);
```

## Tests

`tests/i8080_tests.cpp`:
- the four exercisers from superzazu's README, with its CP/M BDOS stub at &0005 and its stubs at
  &0000 and &0005: TST8080 (exactly 4924 cycles), CPUTEST (255,653,383 cycles), 8080PRE (7,817
  cycles) and 8080EXM (23,803,381,171 cycles). They are local files in
  `tests/data/local/radio86rk/cpu_tests/` and skip if missing; 8080EXM is hidden as `[.slow]`;
- cycle counts, flags, PSW, EI's delay and interrupt entry; HLT and HOLD/HLDA;
- the disassembler; the state round-trip.

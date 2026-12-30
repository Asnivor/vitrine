<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# TI TMS7000 CPU family

Texas Instruments' TMS7000 8-bit microcontrollers: the TMS7000, TMS7020, TMS7040, TMS7041 and
TMS7042, plus the Exelvision TMS7020EXL variant. Vitrine uses the family for the Exelvision EXL 100
and Exeltel (`src/cores/exl100`): a TMS7020EXL (EXL 100) or TMS7040 (Exeltel) main CPU and a TMS7041
or TMS7042 I/O processor with on-chip ROM and extra ports/timer.

## Origin

Ported from MAME's TMS7000 core (BSD-3-Clause; hap and Tim Lindner):
`src/devices/cpu/tms7000/tms7000.cpp`, `tms7000.h`, `tms7000op.cpp`, and Tim Lindner's disassembler
`7000dasm.cpp`, `7000dasm.h`. The notice and licence are kept in `licenses/MAME-tms7000-BSD-3-Clause.txt`
and `THIRD-PARTY-NOTICES.md`.

Changed from MAME: the CPU is `Tms7000<Link>`, a class template over the machine's bus link, so the
per-cycle paths call the link's `read`, `write`, `port_in`, `port_out`, `instruction_start` and
`data_access` directly (no virtual dispatch). A runtime `Tms7000Variant` selects the family member's
RAM size and peripherals rather than a separate class per part. The register pair and flag arithmetic
is the same as MAME's, including the 32-bit underflow semantics of the 16-bit `DECD` instructions
(needed by the Exelvision boot loops). The reset trap, timers, interrupts and savestate archive are in
Vitrine's form; `sync_state()` writes the `"tms7000"` section.

- `tms7000.h`: `Tms7000Variant` (`Tms7000`, `Tms7020`, `Tms7020Exl`, `Tms7040`, `Tms7041`, `Tms7042`)
  and the `Tms7000<Link>` class (construct with the link, variant and clock divider 2 or 4).
- `tms7000.inl`: the instruction set, addressing modes, cycle counts, internal register file and
  peripheral file (IOCNT0/1, port A/B/C/D and DDRs), timers (timer 1/2, prescaler, decrementer,
  INT2/INT5, cascade), external INT1/INT3 with HOLD_LINE pulses, the Exelvision `LVDP` opcode
  (`0xD7` on the Exelvision main CPUs, `Tms7020Exl` and `Tms7040`), and the state archive.
- `tms7000_disassembler.h/.cpp`: `disassemble_tms7000(address, read_byte, variant)`, with MAME's
  opcode/addressing-mode tables and the Exelvision `LVDP` operand.
- The debugger disassembles through `Tms7000Debug`.

## Link

The machine supplies:

```cpp
std::uint8_t read(std::uint16_t address);
void write(std::uint16_t address, std::uint8_t value);
std::uint8_t port_in(int port);          // 0..3 = A..D
void port_out(int port, std::uint8_t value);
void instruction_start(std::uint16_t pc, std::uint8_t sp, bool interrupt);
void data_access(std::uint16_t address, bool write);
```

Addresses below 0x0100 (the internal register file, 128 or 256 bytes) and the peripheral file at
0x0100-0x010B (plus 0x0110-0x0117 on the 70x1/70x2 parts) stay inside the CPU; everything else goes
to the link. The on-chip ROM is mapped by the machine's link (the core maps it at its CPU address).

## Tests

`tests/tms7000_tests.cpp` (tag `[tms7000]`, 8 cases, 89 assertions): reset vector and trap cycle
counts, ALU results and flags (including DAC/DSB, multiply, rotates, `DECD`, `SWAP`), branches, calls
and the stack, ports/DDR/internal and external memory, timer 1, timer 2 and cascade/capture, INT1/INT3
pulses, `LVDP` versus `SWAP` (TMS7020EXL and TMS7040), state round-trip, and the disassembler.

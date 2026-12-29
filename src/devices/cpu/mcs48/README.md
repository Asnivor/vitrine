<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MCS-48 (8048, 8049, 8035, 8039)

Intel's MCS-48 single-chip microcontrollers, `Mcs48<Link>`, and the UPI-41 (8041/8741) built on them: the Amstrad
PCW's keyboard controller (`cores/pcw`) is an 8048 running its own ROM (40027), its printer controller an 8041 (40026).

## Origin

Vitrine's own, written from Intel's *MCS-48 Family of Single Chip Microcomputers User's Manual* (1980): the
instruction set and its cycle counts, the two register banks and the 8-level stack in the internal RAM (PC and
PSW's top four bits pushed, RETR restoring them and ending the interrupt), the timer/event counter (the timer
every 32 machine cycles, the counter on T1's falling edges, the overflow flag JTF tests and clears), the external
interrupt (level, vector 3) and the timer's (vector 7), the quasi-bidirectional ports (a read is the pins ANDed with
the latch), conditional jumps within the page of their address byte, MOVP and MOVP3, SEL MB at the next JMP or
CALL.

- `mcs48.h`: the CPU, header-only over the machine's wiring (no virtual calls). `step()` runs one instruction (or
  takes an interrupt) and returns its machine cycles (1 or 2; one machine cycle is 15 clocks).

The UPI-41 (`Variant::Upi41`, from Intel's *UPI-41A/41AH/42/42AH User's Manual*): the host interface
(`host_read`/`host_write`: the data bus buffer in and out with IBF and OBF, the status register with F0, F1 set from
A0 on a host write, and its own four bits from MOV STS,A), OUT DBB,A, IN A,DBB, JOBF, JNIBF, EN DMA (no
effect here), EN FLAGS (P24 and P25 as `p2_pins()` gives them), and the IBF interrupt (vector 3) in place of /INT.

The 8021 (`Variant::I8021`): the instructions that Intel left in it, with port 0 at `bus_in`/`bus_out`. Its machine cycle is
30 clocks. The Microvision's first cartridges have one.

The 8243 port expander's instructions put the operation, port and data on P2's low half with the PROG strobe when the
machine's Link has a `prog()` (Luxor's ABC 55 and 77 keyboards latch their matrix row with it); without one, MOVD reads 0.

Not modelled: the 8243 itself, the UPI's DMA and flag outputs, the 8042's larger memories, the
Not modelled: the 8243 port expander (MOVD reads 0), the UPI's DMA, the 8042's larger memories, the
single-step and external-access pins, power-down.

`set_timer_read_late` lets MOV A,T see the timer after its own cycle, so that a program can read the 0 of an overflow.
The Kaypro's keyboard needs it (it waits for a value that isn't FF); the other machines' chips read it before, as they did.

## Tests

`tests/mcs48_tests.cpp`: arithmetic and DA, CALL/DJNZ/RET and the stack, the cycle counts of a few instructions,
the timer's overflow interrupt and RETR, the late read of the timer, the ports read through their latches, BUS and the
test pins, register bank 1 with @R indirection, the external interrupt, MOVD's order of P2 and PROG. The PCW's keyboard
tests (`cores/pcw/tests`) run the real 40027
ROM through it.

A machine whose timing hangs on it can give `irq_sampled()`, the /INT pin as the last instruction's last cycle found it;
the interrupt is then taken by that. The Lisa's keyboard does. The other machines give `irq()` alone, as before.

## Disassembler

`mcs48_disasm.cpp` (`disassemble_mcs48`): Intel's mnemonics for every opcode, in the same order as `Mcs48::execute`,
for the debugger's view of a machine's MCS-48 (the PC-6001's 8049 first). `tests/mcs48_disasm_tests.cpp` checks
one- and two-byte instructions and the jump targets.

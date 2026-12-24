<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# RCA CDP1802 (COSMAC)

The processor of the COSMAC VIP, the ELF family, the COMX-35, the Pecom and the Telmac computers. `Cdp1802<Link>` is a
class template over the machine's bus: no function pointers and no virtual calls.

## Where it comes from

Written for Vitrine from RCA's manuals: *User Manual for the CDP1802 COSMAC Microprocessor* (MPM-201) and the CDP1802
datasheet. The order in which DMA, interrupts and fetches follow each other, and what a reset and LOAD do, were checked
against MAME's `src/devices/cpu/cosmac/cosmac.cpp` (BSD-3-Clause, Curt Coder), as behaviour; no code was taken.

- `cdp1802.h`: the CPU. `cycle()` runs one **machine cycle**, eight clocks. A machine advances its clock by eight for each,
  and its video chip sees the cycle's state through `Link::machine_cycle`.
- `cdp1802_disassembler.*`: RCA's mnemonics (`LDI 12h`, `BNZ 0134h`, `SEP R3`).

## Timing

| State | |
|---|---|
| S0 | An opcode's fetch |
| S1 | Its execution: once, twice for the long branches, the long skips and NOP; again and again for IDL |
| S2 | One DMA transfer through R(0), in or out |
| S3 | An interrupt: X and P go to T, then X = 2, P = 1 and IE = 0 |

Requests are looked at in the last cycle of an instruction and after a DMA: DMA in first, then DMA out, then the
interrupt, then the next fetch. After S3 and after the cycle that follows a reset only the DMAs are looked at. The EF
lines are sampled by the branch that tests them.

After a reset I, N and Q are 0 and IE is 1; the first cycle clears X, P and R(0). The other registers keep what they
had; at power on Vitrine clears them, because what a real part starts with is not known.

LOAD (CLEAR and WAIT both low) idles, and each DMA-in request stores the byte on the bus at R(0): how a program is
toggled into an ELF.

Opcode 68 is not an instruction of the 1802 (the 1804 to 1806 use it as a prefix). It runs here as an INP from no port.

## Tests

`tests/cdp1802_tests.cpp` (`[cdp1802]`): every group of instructions against the manual, with cycle counts; every branch
and skip condition; the sequence of states with DMA and an interrupt; IDL; LOAD, RESET and RUN; a state saved between a
long branch's two cycles; the disassembler. Real programs run it in the cores' own tests.

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC V30MZ

`V30mz<Link>` in v30mz.h is the processor of the WonderSwans: an 80186 whose simple instructions take one clock, with a queue
of 16 bytes that fills itself while the bus is free. The Link has the memory and the ports, and says how wide each part is and
how many clocks an access takes; the comment above the class lists its functions. `v30mz_clock()` comes for every clock, so the
rest of the chip goes on in the middle of an instruction.

Ported from Mesen2 @ b9fa69ddc6 `Core/WS/WsCpu.*` and `WsCpuPrefetch.*` (GPL-3.0, by Sour).

- The undefined opcodes do what the chip does: D6 puts the carry into AL, 8D with a register for its memory adds two registers.
- The flags that the manual leaves open are as in Mesen. After a multiplication Z is set on the later chips (`set_newer`).
- A repeated instruction is left between two passes for an interrupt, and goes on from the first of its prefixes.
- `step()` runs an instruction or one pass, and says whether an interrupt came before it.
- The listing is `X86Isa::k80186`'s, in `cpu/x86`.

## Open

- The trap flag's interrupt after each instruction is there, but hasn't been compared with the chip for repeated ones.

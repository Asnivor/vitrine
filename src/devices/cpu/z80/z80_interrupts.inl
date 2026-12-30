// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/Interrupts.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// Converted mechanically from the C# (tools/porting/convert_z80.py); included inside the Z80 class body.
// Keep it close to the original so upstream fixes can be carried across.

void NMI_()
{
  PopulateCURINSTR
      (IDLE,
        IDLE,
        IDLE,
        IDLE,
        DEC16, SPl, SPh,
        TR, ALU, PCl,
        WAIT,
        WR_DEC, SPl, SPh, PCh,
        TR16, PCl, PCh, NMI_V, ZERO,
        WAIT,
        WR, SPl, SPh, ALU);

  PopulateBUSRQ(0, 0, 0, 0, 0, SPh, 0, 0, SPh, 0, 0);
  PopulateMEMRQ(0, 0, 0, 0, 0, SPh, 0, 0, SPh, 0, 0);
  IRQS = 11;
}

// IM 0 with a driven data bus. The acknowledge is an M1 cycle lengthened by two wait states, and the byte the
// device puts on the bus is executed as an instruction: Zilog's Z80 user manual ("Mode 0": the instruction takes
// two more clock cycles than it normally would), MAME z80.cpp take_interrupt. The opcode reaches the decoder at
// T5, where a normal fetch's reaches it at T3, so the instruction's own microcode follows the same way: NOP takes
// 6 T-states, RST p 13 with its return address the unstepped PC and MEMPTR = p. A multi-byte instruction reads its
// operands from memory at PC, as the Z80 does (the device must answer those reads, as an 8259's CALL does).
// Replaces BizHawk's stub, which read and skipped the byte at PC and took no interrupt.
void INTERRUPT_0(ushort src)
{
  PopulateCURINSTR
      (IDLE,
        IDLE,
        IORQ,
        WAIT,
        OP_DB,
        OP);

  PopulateBUSRQ(0, 0, 0, 0, I, 0);
  PopulateMEMRQ(0, 0, 0, 0, I, 0);
  IRQS = 6;
}

void INTERRUPT_1()
{
  PopulateCURINSTR
      (IDLE,
        IDLE,
        IORQ,
        WAIT,
        IDLE,
        TR, ALU, PCl,
        DEC16, SPl, SPh,
        IDLE,
        WAIT,
        WR_DEC, SPl, SPh, PCh,
        TR16, PCl, PCh, IRQ_V, ZERO,
        WAIT,
        WR, SPl, SPh, ALU);

  PopulateBUSRQ(0, 0, 0, 0, I, 0, 0, SPh, 0, 0, SPh, 0, 0);
  PopulateMEMRQ(0, 0, 0, 0, I, 0, 0, SPh, 0, 0, SPh, 0, 0);
  IRQS = 13;
}

void INTERRUPT_2()
{
  PopulateCURINSTR
      (IDLE,
        IDLE,
        IORQ,
        WAIT,
        FTCH_DB,
        IDLE,
        DEC16, SPl, SPh,
        TR16, Z, W, DB, I,
        WAIT,
        WR_DEC, SPl, SPh, PCh,
        IDLE,
        WAIT,
        WR, SPl, SPh, PCl,
        IDLE,
        WAIT,
        RD_INC, PCl, Z, W,
        IDLE,
        WAIT,
        RD, PCh, Z, W);

  PopulateBUSRQ(0, 0, 0, 0, I, 0, 0, SPh, 0, 0, SPh, 0, 0, W, 0, 0, W, 0, 0);
  PopulateMEMRQ(0, 0, 0, 0, I, 0, 0, SPh, 0, 0, SPh, 0, 0, W, 0, 0, W, 0, 0);
  IRQS = 19;
}

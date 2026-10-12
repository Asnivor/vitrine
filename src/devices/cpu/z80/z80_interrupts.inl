// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/Interrupts.cs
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

void INTERRUPT_0(ushort src)
{
  PopulateCURINSTR
      (IDLE,
        IDLE,
        IORQ,
        WAIT,
        IDLE,
        WAIT,
        RD_INC, ALU, PCl, PCh);

  PopulateBUSRQ(0, 0, 0, 0, PCh, 0, 0);
  PopulateMEMRQ(0, 0, 0, 0, PCh, 0, 0);
  IRQS = 7;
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

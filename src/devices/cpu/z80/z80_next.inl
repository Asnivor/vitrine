// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Juergen Buchmueller, Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/z80/z80.lst (what the Z80N's instructions do and how long they take)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// The ZX Spectrum Next's Z80N: 29 more instructions behind the ED prefix. Included inside the Z80 class body, and
// compiled into nothing unless the class was asked for them (the template's `kNext`).

enum NextStep : ushort {
  NextSwapNibbles, NextMirror, NextTest,
  NextShiftLeft, NextShiftArithmetic, NextShiftRight, NextShiftFill, NextRotate,
  NextMultiply, NextAddHlA, NextAddDeA, NextAddBcA, NextAddHlWord, NextAddDeWord, NextAddBcWord,
  NextOutAndStep, NextRegisterByte, NextRegisterA, NextPixelDown, NextPixelAddress, NextSetA, NextJumpIn,
  NextReadPattern, NextWriteMasked, NextWriteAndStep, NextStepUp, NextStepDown, NextStepPattern,
};

// The instructions' opcodes; false for one that isn't the Z80N's (or the Z80's) and does nothing.
bool DecodeNext()
{
  switch (opcode)
  {
    case 0x23: NextAtOnce(NextSwapNibbles);      return true; // SWAPNIB
    case 0x24: NextAtOnce(NextMirror);           return true; // MIRROR A
    case 0x27: // TEST n
      PopulateCURINSTR(IDLE, IDLE, WAIT, NEXT_OP, NextTest);
      PopulateBUSRQ(0, PCh, 0, 0);
      PopulateMEMRQ(0, PCh, 0, 0);
      IRQS = 4;
      return true;
    case 0x28: NextAtOnce(NextShiftLeft);        return true; // BSLA DE,B
    case 0x29: NextAtOnce(NextShiftArithmetic);  return true; // BSRA DE,B
    case 0x2A: NextAtOnce(NextShiftRight);       return true; // BSRL DE,B
    case 0x2B: NextAtOnce(NextShiftFill);        return true; // BSRF DE,B
    case 0x2C: NextAtOnce(NextRotate);           return true; // BRLC DE,B
    case 0x30: NextAtOnce(NextMultiply);         return true; // MUL D,E
    case 0x31: NextAtOnce(NextAddHlA);           return true; // ADD HL,A
    case 0x32: NextAtOnce(NextAddDeA);           return true; // ADD DE,A
    case 0x33: NextAtOnce(NextAddBcA);           return true; // ADD BC,A
    case 0x34: NextAddWord(NextAddHlWord);       return true; // ADD HL,nn
    case 0x35: NextAddWord(NextAddDeWord);       return true; // ADD DE,nn
    case 0x36: NextAddWord(NextAddBcWord);       return true; // ADD BC,nn
    case 0x8A: // PUSH nn (the high byte comes first)
      PopulateCURINSTR
          (IDLE,
            IDLE,
            WAIT,
            RD_INC, W, PCl, PCh,
            IDLE,
            WAIT,
            RD_INC, Z, PCl, PCh,
            IDLE,
            IDLE,
            DEC16, SPl, SPh,
            IDLE,
            WAIT,
            WR_DEC, SPl, SPh, W,
            IDLE,
            WAIT,
            WR, SPl, SPh, Z);
      PopulateBUSRQ(0, PCh, 0, 0, PCh, 0, 0, I, I, I, SPh, 0, 0, SPh, 0, 0);
      PopulateMEMRQ(0, PCh, 0, 0, PCh, 0, 0, 0, 0, 0, SPh, 0, 0, SPh, 0, 0);
      IRQS = 16;
      return true;
    case 0x90: // OUTINB
      PopulateCURINSTR(IDLE, IDLE, IDLE, WAIT, RD, ALU, L, H, IDLE, IDLE, WAIT, NEXT_OP, NextOutAndStep);
      PopulateBUSRQ(0, I, H, 0, 0, BIO1, BIO2, BIO3, BIO4);
      PopulateMEMRQ(0, 0, H, 0, 0, BIO1, BIO2, BIO3, BIO4);
      IRQS = 9;
      return true;
    case 0x91: // NEXTREG n,n
      PopulateCURINSTR
          (IDLE,
            IDLE,
            WAIT,
            RD_INC, Z, PCl, PCh,
            IDLE,
            WAIT,
            RD_INC, ALU, PCl, PCh,
            IDLE,
            IDLE,
            IDLE,
            IDLE,
            IDLE,
            NEXT_OP, NextRegisterByte);
      PopulateBUSRQ(0, PCh, 0, 0, PCh);
      PopulateMEMRQ(0, PCh, 0, 0, PCh);
      IRQS = 13;
      return true;
    case 0x92: // NEXTREG n,A
      PopulateCURINSTR
          (IDLE,
            IDLE,
            WAIT,
            RD_INC, Z, PCl, PCh,
            IDLE,
            IDLE,
            IDLE,
            IDLE,
            IDLE,
            NEXT_OP, NextRegisterA);
      PopulateBUSRQ(0, PCh);
      PopulateMEMRQ(0, PCh);
      IRQS = 10;
      return true;
    case 0x93: NextAtOnce(NextPixelDown);        return true; // PIXELDN
    case 0x94: NextAtOnce(NextPixelAddress);     return true; // PIXELAD
    case 0x95: NextAtOnce(NextSetA);             return true; // SETAE
    case 0x98: // JP (C)
      PopulateCURINSTR(IDLE, IDLE, IDLE, WAIT, NEXT_OP, NextJumpIn, IDLE);
      PopulateBUSRQ(0, BIO1, BIO2, BIO3, BIO4, 0);
      PopulateMEMRQ(0, BIO1, BIO2, BIO3, BIO4, 0);
      IRQS = 6;
      return true;
    case 0xA4: NextCopy(NextStepUp, 0);          return true; // LDIX
    case 0xA5: // LDWS
      PopulateCURINSTR(IDLE, IDLE, WAIT, RD, ALU, L, H, IDLE, WAIT, NEXT_OP, NextWriteAndStep);
      PopulateBUSRQ(0, H, 0, 0, D, 0, 0);
      PopulateMEMRQ(0, H, 0, 0, D, 0, 0);
      IRQS = 7;
      return true;
    case 0xAC: NextCopy(NextStepDown, 0);        return true; // LDDX
    case 0xB4: NextCopy(NextStepUp, 1);          return true; // LDIRX
    case 0xB7: // LDPIRX
      PopulateCURINSTR
          (IDLE,
            IDLE,
            WAIT,
            NEXT_OP, NextReadPattern,
            IDLE,
            WAIT,
            NEXT_OP, NextWriteMasked,
            IDLE,
            NEXT_OP, NextStepPattern, 1);
      PopulateBUSRQ(0, H, 0, 0, D, 0, 0, D, D);
      PopulateMEMRQ(0, H, 0, 0, D);
      IRQS = 9;
      return true;
    case 0xBC: NextCopy(NextStepDown, 1);        return true; // LDDRX
    default: return false;
  }
}

void NextAtOnce(ushort step)
{
  PopulateCURINSTR(NEXT_OP, step);
  PopulateBUSRQ(0);
  PopulateMEMRQ(0);
  IRQS = 1;
}

void NextAddWord(ushort step)
{
  PopulateCURINSTR(IDLE, IDLE, WAIT, RD_INC, Z, PCl, PCh, IDLE, WAIT, NEXT_OP, step, IDLE, IDLE);
  PopulateBUSRQ(0, PCh, 0, 0, PCh, 0, 0, I, I);
  PopulateMEMRQ(0, PCh, 0, 0, PCh);
  IRQS = 9;
}

// LDIX and the rest: LDI, but a byte that is the same as A isn't written.
void NextCopy(ushort step, ushort repeats)
{
  PopulateCURINSTR
      (IDLE,
        IDLE,
        WAIT,
        RD, ALU, L, H,
        IDLE,
        WAIT,
        NEXT_OP, NextWriteMasked,
        IDLE,
        NEXT_OP, step, repeats);
  PopulateBUSRQ(0, H, 0, 0, D, 0, 0, D, D);
  PopulateMEMRQ(0, H, 0, 0, D);
  IRQS = 9;
}

void NextAdd(ushort low, ushort high, unsigned amount)
{
  set_reg16(low, high, static_cast<ushort>(reg16(low, high) + amount));
}

// BC counts, and the instruction runs again while there is something left.
void NextRepeat()
{
  DEC16_Func(C, B);
  if (cur_instr[static_cast<std::size_t>(instr_pntr++)] != 0 && reg16(C, B) != 0)
  {
    PopulateCURINSTR(DEC16, PCl, PCh, DEC16, PCl, PCh, IDLE, IDLE, IDLE);
    PopulateBUSRQ(D, D, D, D, D);
    PopulateMEMRQ(0);
    IRQS = 5;
    instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
    I_skip = true;
  }
}

void ExecuteNext(ushort step)
{
  constexpr unsigned kLongestShift = 16; // (of the five bits of B that count)
  const unsigned de = reg16(E, D);
  const unsigned shift = std::min(static_cast<unsigned>(Regs[B] & 31), kLongestShift);
  switch (step)
  {
    case NextSwapNibbles:
      Regs[A] = static_cast<ushort>(((Regs[A] << 4) | (Regs[A] >> 4)) & 0xFF);
      break;
    case NextMirror:
    {
      unsigned mirrored = 0;
      for (int bit = 0; bit < 8; ++bit)
      {
        mirrored |= ((Regs[A] >> bit) & 1u) << (7 - bit);
      }
      Regs[A] = static_cast<ushort>(mirrored);
      break;
    }
    case NextTest:
    {
      Read_INC_Func(ALU, PCl, PCh);
      const ushort a = Regs[A];
      AND8_Func(A, ALU);
      Regs[A] = a;
      break;
    }
    case NextShiftLeft:
      set_reg16(E, D, static_cast<ushort>(de << shift));
      break;
    case NextShiftArithmetic:
      set_reg16(E, D, static_cast<ushort>(((de & 0x8000) != 0 ? de | 0xFFFF0000u : de) >> shift));
      break;
    case NextShiftRight:
      set_reg16(E, D, static_cast<ushort>(de >> shift));
      break;
    case NextShiftFill:
      set_reg16(E, D, static_cast<ushort>((de | 0xFFFF0000u) >> shift));
      break;
    case NextRotate:
      set_reg16(E, D, static_cast<ushort>((de << (Regs[B] & 15)) | (de >> (16 - (Regs[B] & 15)))));
      break;
    case NextMultiply: set_reg16(E, D, static_cast<ushort>(Regs[D] * Regs[E])); break;
    case NextAddHlA: NextAdd(L, H, Regs[A]); break;
    case NextAddDeA: NextAdd(E, D, Regs[A]); break;
    case NextAddBcA: NextAdd(C, B, Regs[A]); break;
    case NextAddHlWord:
      Read_INC_Func(W, PCl, PCh);
      NextAdd(L, H, reg16(Z, W));
      break;
    case NextAddDeWord:
      Read_INC_Func(W, PCl, PCh);
      NextAdd(E, D, reg16(Z, W));
      break;
    case NextAddBcWord:
      Read_INC_Func(W, PCl, PCh);
      NextAdd(C, B, reg16(Z, W));
      break;
    case NextOutAndStep:
      OUT_Func(C, B, ALU);
      INC16_Func(L, H);
      break;
    case NextRegisterByte: _link.WriteNextRegister(static_cast<byte>(Regs[Z]), static_cast<byte>(Regs[ALU])); break;
    case NextRegisterA: _link.WriteNextRegister(static_cast<byte>(Regs[Z]), static_cast<byte>(Regs[A])); break;
    case NextPixelDown: // the address of the pixel below, on the Spectrum's screen
    {
      unsigned hl = reg16(L, H);
      if ((hl & 0x0700) != 0x0700)
      {
        hl += 0x0100;
      }
      else if ((hl & 0x00E0) != 0x00E0)
      {
        hl = (hl & 0xF8FF) + 0x0020;
      }
      else
      {
        hl = (hl & 0xF81F) + 0x0800;
      }
      set_reg16(L, H, static_cast<ushort>(hl));
      break;
    }
    case NextPixelAddress: // of the pixel at E across and D down
    {
      const unsigned y = Regs[D];
      set_reg16(L, H, static_cast<ushort>(0x4000 + ((y & 0xC0) << 5) + ((y & 0x07) << 8) + ((y & 0x38) << 2) +
                                          (Regs[E] >> 3)));
      break;
    }
    case NextSetA: Regs[A] = static_cast<ushort>(0x80 >> (Regs[E] & 7)); break;
    case NextJumpIn: // one of 256 places, 64 bytes each, in the 16K that PC is in
    {
      const byte value = _link.ReadHardware(reg16(C, B));
      Regs[DB] = value;
      RegPC = static_cast<ushort>((RegPC & 0xC000) + (value << 6));
      break;
    }
    case NextReadPattern: // one of eight bytes, from the row's start
      Regs[ALU] = _link.ReadMemory(static_cast<ushort>((reg16(L, H) & 0xFFF8) + (Regs[E] & 7)));
      Regs[DB] = Regs[ALU];
      break;
    case NextWriteMasked:
      if (Regs[ALU] != Regs[A])
      {
        Write_Func(E, D, ALU);
      }
      break;
    case NextWriteAndStep:
      Write_Func(E, D, ALU);
      Regs[L] = static_cast<ushort>((Regs[L] + 1) & 0xFF);
      INC8_Func(D);
      break;
    case NextStepUp:
      INC16_Func(L, H);
      INC16_Func(E, D);
      NextRepeat();
      break;
    case NextStepDown: // (DE goes up here too)
      DEC16_Func(L, H);
      INC16_Func(E, D);
      NextRepeat();
      break;
    case NextStepPattern:
      INC16_Func(E, D);
      NextRepeat();
      break;
    default: break;
  }
}

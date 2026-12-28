// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/Z80A.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// Converted mechanically from the C# (tools/porting/convert_z80.py); included inside the Z80 class body.
// Keep it close to the original so upstream fixes can be carried across.

void ExecuteOne()
{
  bus_pntr++; mem_pntr++;
  switch (cur_instr[instr_pntr++])
  {
    case IDLE:
      // do nothing
      break;
    case OP:
      // should never reach here

      break;
    case OP_F:
      // A new instruction begins, so whatever the last one did to the flags is now Q's job to
      // remember. Clearing Q here is what makes an instruction that never writes F leave zero
      // behind for the next SCF or CCF to see.
      QPrev = Q;
      Q = 0;
      _ldAirJustSetP = false;

      // Read the opcode of the next instruction
      _link.OnExecFetch(RegPC);
      if (TraceCallback) {
        TraceCallback(nullptr);
      }
      opcode = _link.FetchMemory(RegPC++);
      FetchInstruction();

      temp_R = static_cast<byte>(Regs[R] & 0x7F);
      temp_R++;
      temp_R &= 0x7F;
      Regs[R] = static_cast<byte>((Regs[R] & 0x80) | temp_R);
      ++FetchCount;

      instr_pntr = bus_pntr = mem_pntr = irq_pntr = 0;
      I_skip = true;
      break;
    case HALT:
      // The HALT's own M1 has already stepped R. It used to step again here, and the halted loop
      // then ran this one-cycle op every T-state, so R climbed four times too fast: Arnold's
      // rtestopcodes ("(IM1) HALT", IM 2, IM 0) read R one high after a single halted cycle, and
      // FUSE expects R = 1 after HALT. See HALT_NOP.
      halted = true;
      // NOTE: Check how halt state effects the DB
      Regs[DB] = 0xFF;
      break;
    case OP_DB:
      opcode = static_cast<byte>(Regs[DB]);
      FetchInstruction();
      instr_pntr = bus_pntr = mem_pntr = irq_pntr = 0;
      I_skip = true;
      break;
    case HALT_NOP:
      temp_R = static_cast<byte>(Regs[R] & 0x7F);
      temp_R++;
      temp_R &= 0x7F;
      Regs[R] = static_cast<byte>((Regs[R] & 0x80) | temp_R);
      ++FetchCount;
      break;
    case RD:
      [&] { const auto a = take<3>(); Read_Func(a[0], a[1], a[2]); }();
      break;
    case WR:
      [&] { const auto a = take<3>(); Write_Func(a[0], a[1], a[2]); }();
      break;
    case RD_INC:
      [&] { const auto a = take<3>(); Read_INC_Func(a[0], a[1], a[2]); }();
      break;
    case RD_INC_TR_PC:
      [&] { const auto a = take<4>(); Read_INC_TR_PC_Func(a[0], a[1], a[2], a[3]); }();
      break;
    case RD_OP:
      if (cur_instr[instr_pntr++] == 1) { [&] { const auto a = take<3>(); Read_INC_Func(a[0], a[1], a[2]); }(); }
      else { [&] { const auto a = take<3>(); Read_Func(a[0], a[1], a[2]); }(); }

      switch (cur_instr[instr_pntr++])
      {
        case ADD8:
          [&] { const auto a = take<2>(); ADD8_Func(a[0], a[1]); }();
          break;
        case ADC8:
          [&] { const auto a = take<2>(); ADC8_Func(a[0], a[1]); }();
          break;
        case SUB8:
          [&] { const auto a = take<2>(); SUB8_Func(a[0], a[1]); }();
          break;
        case SBC8:
          [&] { const auto a = take<2>(); SBC8_Func(a[0], a[1]); }();
          break;
        case AND8:
          [&] { const auto a = take<2>(); AND8_Func(a[0], a[1]); }();
          break;
        case XOR8:
          [&] { const auto a = take<2>(); XOR8_Func(a[0], a[1]); }();
          break;
        case OR8:
          [&] { const auto a = take<2>(); OR8_Func(a[0], a[1]); }();
          break;
        case CP8:
          [&] { const auto a = take<2>(); CP8_Func(a[0], a[1]); }();
          break;
        case TR:
          [&] { const auto a = take<2>(); TR_Func(a[0], a[1]); }();
          break;
      }
      break;
    case WR_INC:
      [&] { const auto a = take<3>(); Write_INC_Func(a[0], a[1], a[2]); }();
      break;
    case WR_DEC:
      [&] { const auto a = take<3>(); Write_DEC_Func(a[0], a[1], a[2]); }();
      break;
    case WR_TR_PC:
      [&] { const auto a = take<3>(); Write_TR_PC_Func(a[0], a[1], a[2]); }();
      break;
    case WR_INC_WA:
      [&] { const auto a = take<3>(); Write_INC_Func(a[0], a[1], a[2]); }();
      Regs[W] = Regs[A];
      break;
    case TR:
      [&] { const auto a = take<2>(); TR_Func(a[0], a[1]); }();
      break;
    case TR16:
      [&] { const auto a = take<4>(); TR16_Func(a[0], a[1], a[2], a[3]); }();
      break;
    case ADD16:
      [&] { const auto a = take<4>(); ADD16_Func(a[0], a[1], a[2], a[3]); }();
      break;
    case ADD8:
      [&] { const auto a = take<2>(); ADD8_Func(a[0], a[1]); }();
      break;
    case SUB8:
      [&] { const auto a = take<2>(); SUB8_Func(a[0], a[1]); }();
      break;
    case ADC8:
      [&] { const auto a = take<2>(); ADC8_Func(a[0], a[1]); }();
      break;
    case ADC16:
      [&] { const auto a = take<4>(); ADC_16_Func(a[0], a[1], a[2], a[3]); }();
      break;
    case SBC8:
      [&] { const auto a = take<2>(); SBC8_Func(a[0], a[1]); }();
      break;
    case SBC16:
      [&] { const auto a = take<4>(); SBC_16_Func(a[0], a[1], a[2], a[3]); }();
      break;
    case INC16:
      [&] { const auto a = take<2>(); INC16_Func(a[0], a[1]); }();
      break;
    case INC8:
      INC8_Func(cur_instr[instr_pntr++]);
      break;
    case DEC16:
      [&] { const auto a = take<2>(); DEC16_Func(a[0], a[1]); }();
      break;
    case DEC8:
      DEC8_Func(cur_instr[instr_pntr++]);
      break;
    case RLC:
      RLC_Func(cur_instr[instr_pntr++]);
      break;
    case RL:
      RL_Func(cur_instr[instr_pntr++]);
      break;
    case RRC:
      RRC_Func(cur_instr[instr_pntr++]);
      break;
    case RR:
      RR_Func(cur_instr[instr_pntr++]);
      break;
    case CPL:
      CPL_Func(cur_instr[instr_pntr++]);
      break;
    case DA:
      DA_Func(cur_instr[instr_pntr++]);
      break;
    case SCF:
      SCF_Func(cur_instr[instr_pntr++]);
      break;
    case CCF:
      CCF_Func(cur_instr[instr_pntr++]);
      break;
    case AND8:
      [&] { const auto a = take<2>(); AND8_Func(a[0], a[1]); }();
      break;
    case XOR8:
      [&] { const auto a = take<2>(); XOR8_Func(a[0], a[1]); }();
      break;
    case OR8:
      [&] { const auto a = take<2>(); OR8_Func(a[0], a[1]); }();
      break;
    case CP8:
      [&] { const auto a = take<2>(); CP8_Func(a[0], a[1]); }();
      break;
    case SLA:
      SLA_Func(cur_instr[instr_pntr++]);
      break;
    case SRA:
      SRA_Func(cur_instr[instr_pntr++]);
      break;
    case SRL:
      SRL_Func(cur_instr[instr_pntr++]);
      break;
    case SLL:
      SLL_Func(cur_instr[instr_pntr++]);
      break;
    case BIT:
      [&] { const auto a = take<2>(); BIT_Func(a[0], a[1]); }();
      break;
    case I_BIT:
      [&] { const auto a = take<2>(); I_BIT_Func(a[0], a[1]); }();
      break;
    case RES:
      [&] { const auto a = take<2>(); RES_Func(a[0], a[1]); }();
      break;
    case SET:
      [&] { const auto a = take<2>(); SET_Func(a[0], a[1]); }();
      break;
    case EI:
      // EI sets both flip-flops at once; what waits is only the acceptance of an interrupt, until the
      // instruction after it has finished. Setting them a boundary late made EI; LD A,R read P/V = 0
      // where a Z80 reads 1 - Arnold's cpu test ("ld a,r/ld a,i p/v int"), and FUSE's EI case.
      iff1 = iff2 = true;
      EI_pending = 2;
      break;
    case DI:
      iff1 = iff2 = false;
      // DI also cancels an EI still waiting out its one-instruction delay. Without this, EI; DI counted
      // down at the end of the DI and switched interrupts back on, so an interrupt could be taken
      // straight after a DI - z80test's EI+DI, and with the handler's own EI, IM N after it.
      EI_pending = 0;
      break;
    case EXCH:
      EXCH_16_Func(F_s, A_s, F, A);
      break;
    case EXX:
      EXCH_16_Func(C_s, B_s, C, B);
      EXCH_16_Func(E_s, D_s, E, D);
      EXCH_16_Func(L_s, H_s, L, H);
      break;
    case EXCH_16:
      [&] { const auto a = take<4>(); EXCH_16_Func(a[0], a[1], a[2], a[3]); }();
      break;
    case PREFIX:
      src_t = PRE_SRC;

      NO_prefix = false;
      if (PRE_SRC == CBpre) { CB_prefix = true; }
      if (PRE_SRC == EXTDpre) { EXTD_prefix = true; }
      if (PRE_SRC == IXpre) { IX_prefix = true; }
      if (PRE_SRC == IYpre) { IY_prefix = true; }
      if (PRE_SRC == IXCBpre) { IXCB_prefix = true; }
      if (PRE_SRC == IYCBpre) { IYCB_prefix = true; }

      // only the first prefix in a double prefix increases R, although I don't know how / why
      if (PRE_SRC < 4)
      {
        temp_R = static_cast<byte>(Regs[R] & 0x7F);
        temp_R++;
        temp_R &= 0x7F;
        Regs[R] = static_cast<byte>((Regs[R] & 0x80) | temp_R);
        ++FetchCount;
      }

      opcode = _link.FetchMemory(RegPC++);
      FetchInstruction();
      instr_pntr = bus_pntr = mem_pntr = irq_pntr = 0;
      I_skip = true;

      // for prefetched case, the PC stays on the BUS one cycle longer
      if ((src_t == IXCBpre) || (src_t == IYCBpre)) { BUSRQ[0] = PCh; }

      break;
    case ASGN:
      [&] { const auto a = take<2>(); ASGN_Func(a[0], a[1]); }();
      break;
    case ADDS:
      [&] { const auto a = take<4>(); ADDS_Func(a[0], a[1], a[2], a[3]); }();
      break;
    case EI_RETI:
      // NOTE: This is needed for systems using multiple interrupt sources, it triggers the next interrupt
      // Not currently implemented here
      iff1 = iff2;
      break;
    case EI_RETN:
      iff1 = iff2;
      if constexpr (kNext) {
        _link.OnRetn();
      }
      break;
    case OUT:
      [&] { const auto a = take<3>(); OUT_Func(a[0], a[1], a[2]); }();
      break;
    case OUT_INC:
      [&] { const auto a = take<3>(); OUT_INC_Func(a[0], a[1], a[2]); }();
      break;
    case IN:
      [&] { const auto a = take<3>(); IN_Func(a[0], a[1], a[2]); }();
      break;
    case IN_INC:
      [&] { const auto a = take<3>(); IN_INC_Func(a[0], a[1], a[2]); }();
      break;
    case IN_A_N_INC:
      [&] { const auto a = take<3>(); IN_A_N_INC_Func(a[0], a[1], a[2]); }();
      break;
    case NEG:
      NEG_8_Func(cur_instr[instr_pntr++]);
      break;
    case INT_MODE:
      interruptMode = cur_instr[instr_pntr++];
      break;
    case RRD:
      [&] { const auto a = take<2>(); RRD_Func(a[0], a[1]); }();
      break;
    case RLD:
      [&] { const auto a = take<2>(); RLD_Func(a[0], a[1]); }();
      break;
    case SET_FL_LD_R:
      DEC16_Func(C, B);
      SET_FL_LD_Func();

      Ztemp1 = cur_instr[instr_pntr++];
      Ztemp2 = cur_instr[instr_pntr++];
      Ztemp3 = cur_instr[instr_pntr++];

      if (((Regs[C] | (Regs[B] << 8)) != 0) && (Ztemp3 > 0))
      {
        BlockRepeatFlags(false);

        PopulateCURINSTR
          (DEC16, PCl, PCh,
              DEC16, PCl, PCh,
              TR16, Z, W, PCl, PCh,
              INC16, Z, W,
              Ztemp2, E, D);

        PopulateBUSRQ(D, D, D, D, D);
        PopulateMEMRQ(0, 0, 0, 0, 0);
        IRQS = 5;

        instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
        I_skip = true;
      }
      else
      {
        if (Ztemp2 == INC16) { INC16_Func(E, D); }
        else { DEC16_Func(E, D); }
      }
      break;
    case SET_FL_CP_R:
      SET_FL_CP_Func();

      Ztemp1 = cur_instr[instr_pntr++];
      Ztemp2 = cur_instr[instr_pntr++];
      Ztemp3 = cur_instr[instr_pntr++];

      if (((Regs[C] | (Regs[B] << 8)) != 0) && (Ztemp3 > 0) && !FlagZ)
      {
        BlockRepeatFlags(false);

        PopulateCURINSTR
          (DEC16, PCl, PCh,
              DEC16, PCl, PCh,
              TR16, Z, W, PCl, PCh,
              INC16, Z, W,
              Ztemp2, L, H);

        PopulateBUSRQ(H, H, H, H, H);
        PopulateMEMRQ(0, 0, 0, 0, 0);
        IRQS = 5;

        instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
        I_skip = true;
      }
      else
      {
        if (Ztemp2 == INC16) { INC16_Func(L, H); }
        else { DEC16_Func(L, H); }
      }
      break;
    case SET_FL_IR:
      dest_t = cur_instr[instr_pntr++];
      TR_Func(dest_t, cur_instr[instr_pntr++]);
      SET_FL_IR_Func(dest_t);
      break;
    case FTCH_DB:
      FTCH_DB_Func();
      break;
    case WAIT:
      if (FlagW)
      {
        instr_pntr--; bus_pntr--; mem_pntr--;
        I_skip = true;
      }
      break;
    case RST:
      Regs[Z] = cur_instr[instr_pntr++];
      Regs[W] = 0;
      break;
    case REP_OP_I:
      [&] { const auto a = take<3>(); Write_Func(a[0], a[1], a[2]); }();

      Ztemp4 = cur_instr[instr_pntr++];
      if (Ztemp4 == DEC16)
      {
        TR16_Func(Z, W, C, B);
        DEC16_Func(Z, W);
        DEC8_Func(B);

        // take care of other flags
        // taken from 'undocumented z80 documented' and Fuse
        FlagN = bit_of(Regs[ALU], 7);
        FlagH = FlagC = ((Regs[ALU] + Regs[C] - 1) & 0xFF) < Regs[ALU];
        FlagP = TableParity[((Regs[ALU] + Regs[C] - 1) & 7) ^ Regs[B]];
        Q = Regs[F];
      }
      else
      {
        TR16_Func(Z, W, C, B);
        INC16_Func(Z, W);
        DEC8_Func(B);

        // take care of other flags
        // taken from 'undocumented z80 documented' and Fuse
        FlagN = bit_of(Regs[ALU], 7);
        FlagH = FlagC = ((Regs[ALU] + Regs[C] + 1) & 0xFF) < Regs[ALU];
        FlagP = TableParity[((Regs[ALU] + Regs[C] + 1) & 7) ^ Regs[B]];
        Q = Regs[F];
      }

      Ztemp1 = cur_instr[instr_pntr++];
      Ztemp2 = cur_instr[instr_pntr++];
      Ztemp3 = cur_instr[instr_pntr++];

      if ((Regs[B] != 0) && (Ztemp3 > 0))
      {
        BlockRepeatFlags(true);

        // WZ takes the instruction's own address plus one on the extra M-cycle that walks PC back,
        // exactly as the memory block instructions above do. This was two IDLEs, so INIR and
        // INDR left WZ untouched where LDxR and CPxR set it - which is what z80memptr's
        // INIR->NOP' and INDR->NOP' detect. OTIR/OTDR are left alone: they pass that suite as
        // they are, and changing them on a guess would be trading a pass for a hope.
        PopulateCURINSTR
          (DEC16, PCl, PCh,
              DEC16, PCl, PCh,
              TR16, Z, W, PCl, PCh,
              INC16, Z, W,
              Ztemp2, L, H);

        PopulateBUSRQ(H, H, H, H, H);
        PopulateMEMRQ(0, 0, 0, 0, 0);
        IRQS = 5;

        instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
        I_skip = true;
      }
      else
      {
        if (Ztemp2 == INC16) { INC16_Func(L, H); }
        else { DEC16_Func(L, H); }
      }
      break;
    case REP_OP_O:
    {
      // OUTI, OUTD, OTIR and OTDR decrement B *before* the port address goes on the bus: "After the
      // byte counter (B) is decremented ... its decremented value is placed on the top half (A8
      // through A15) of the address bus" (Zilog Z80 CPU User Manual, OUTI). The CPC depends on it:
      // the standard way to feed the Gate Array or the CRTC from a table is INC B / OUTI, and with
      // the old order those writes went to the port above. Pinball Dreams' loader, for one, never
      // mapped its second bank and jumped into empty memory.
      ushort portLow = cur_instr[instr_pntr++];
      ushort portHigh = cur_instr[instr_pntr++];
      ushort value = cur_instr[instr_pntr++];
      DEC8_Func(B);
      OUT_Func(portLow, portHigh, value);

      Ztemp4 = cur_instr[instr_pntr++];
      if (Ztemp4 == DEC16)
      {
        DEC16_Func(L, H);
        TR16_Func(Z, W, C, B);
        DEC16_Func(Z, W);
      }
      else
      {
        INC16_Func(L, H);
        TR16_Func(Z, W, C, B);
        INC16_Func(Z, W);
      }

      // take care of other flags
      // taken from 'undocumented z80 documented'
      FlagN = bit_of(Regs[ALU], 7);
      FlagH = FlagC = (Regs[ALU] + Regs[L]) > 0xFF;
      FlagP = TableParity[((Regs[ALU] + Regs[L]) & 7) ^ (Regs[B])];
      Q = Regs[F];

      Ztemp1 = cur_instr[instr_pntr++];
      Ztemp2 = cur_instr[instr_pntr++];
      Ztemp3 = cur_instr[instr_pntr++];

      if ((Regs[B] != 0) && (Ztemp3 > 0))
      {
        BlockRepeatFlags(true);

        PopulateCURINSTR
          (IDLE,
              IDLE,
              DEC16, PCl, PCh,
              DEC16, PCl, PCh,
              IDLE);

        PopulateBUSRQ(B, B, B, B, B);
        PopulateMEMRQ(0, 0, 0, 0, 0);
        IRQS = 5;

        instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
        I_skip = true;
      }
      break;
    }

    case IORQ:
      _link.IRQACKCallback();
      break;
    default:
      if constexpr (kNext) {
        ExecuteNext(cur_instr[static_cast<std::size_t>(instr_pntr++)]);
      }
      break;
  }

  if (I_skip)
  {
    I_skip = false;
  }
  else if (++irq_pntr == IRQS)
  {
    if (EI_pending > 0)
    {
      EI_pending--;
    }

    // An instruction boundary, where the interrupt is sampled: a system may raise one here (an RZX
    // recording's frames end at a boundary).
    if constexpr (requires { _link.OnInstructionEnd(); }) {
      _link.OnInstructionEnd();
    }

    // NMI has priority
    if (nonMaskableInterruptPending)
    {
      nonMaskableInterruptPending = false;

      if (TraceCallback) {
        TraceCallback("====NMI====");
      }

      iff2 = iff1;
      iff1 = false;
      NMI_();
      _link.NMICallback();
      instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;

      temp_R = static_cast<byte>(Regs[R] & 0x7F);
      temp_R++;
      temp_R &= 0x7F;
      Regs[R] = static_cast<byte>((Regs[R] & 0x80) | temp_R);

      halted = false;
    }
    // if we are processing an interrrupt, we need to modify the instruction vector
    else if (iff1 && FlagI && EI_pending == 0)
    {
      // The NMOS Z80's LD A,I / LD A,R quirk: an interrupt accepted at the end of either leaves P/V
      // reading 0, not IFF2. Arnold's cpu test ("ld a,r/ld a,i p/v int") expects exactly the two
      // delays that land the interrupt there to read 0.
      if (_ldAirJustSetP && !Cmos) Regs[F] = static_cast<ushort>(Regs[F] & ~0x04);

      iff1 = iff2 = false;
      EI_pending = 0;

      if (TraceCallback) {
        TraceCallback("====IRQ====");
      }

      switch (interruptMode)
      {
        case 0:
        {
          // IM 0 executes whatever the device puts on the data bus during the acknowledge. Nothing
          // drives it on the Spectrum or the CPC, so the pull-ups read &FF - RST 38, which is exactly
          // IM 1's call, at IM 1's 13 T-states. A driven bus (the Plus ASIC's vector, an interrupt
          // controller's RST or NOP) is decoded as the next instruction: see INTERRUPT_0.
          const byte bus = _link.FetchDB();
          if (bus == 0xFF) INTERRUPT_1();
          else
          {
            Regs[DB] = bus;
            INTERRUPT_0(0);
          }
          break;
        }
        case 1:
          INTERRUPT_1();
          break;
        case 2:
          INTERRUPT_2();
          break;
      }
      _link.IRQCallback();
      instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;

      temp_R = static_cast<byte>(Regs[R] & 0x7F);
      temp_R++;
      temp_R &= 0x7F;
      Regs[R] = static_cast<byte>((Regs[R] & 0x80) | temp_R);

      halted = false;
    }
    // otherwise start a new normal access
    else if (!halted)
    {
      PopulateCURINSTR
          (IDLE,
            WAIT,
            OP_F,
            OP);

      PopulateBUSRQ(PCh, 0, 0, 0);
      PopulateMEMRQ(PCh, 0, 0, 0);
      IRQS = 4;

      instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
    }
    else
    {
      // Halted: the CPU runs internal NOPs, each a 4 T-state M1 that refreshes (R + 1), and samples
      // the interrupt at the end of each.
      PopulateCURINSTR
          (IDLE,
            IDLE,
            IDLE,
            HALT_NOP);

      PopulateBUSRQ(0, 0, 0, 0);
      PopulateMEMRQ(0, 0, 0, 0);
      IRQS = 4;

      instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
    }
  }

  TotalExecutedCycles++;
}

void BlockRepeatFlags(bool ioVariant)
{
  // PC still points past the two-byte instruction at this point; the rule is stated against the
  // prefix, and the microcode below is what walks PC back there.
  int pc = (RegPC - 2) & 0xFFFF;
  Flag5 = (pc & 0x2000) != 0;
  Flag3 = (pc & 0x0800) != 0;

  if (ioVariant)
  {
    int b = Regs[B];

    if (!FlagC)
    {
      FlagP = FlagP ^ TableParity[b & 0x07] ^ true;
    }
    else if ((Regs[ALU] & 0x80) != 0)
    {
      FlagP = FlagP ^ TableParity[(b - 1) & 0x07] ^ true;
      FlagH = (b & 0x0F) == 0x00;
    }
    else
    {
      FlagP = FlagP ^ TableParity[(b + 1) & 0x07] ^ true;
      FlagH = (b & 0x0F) == 0x0F;
    }
  }

  Q = Regs[F];
}

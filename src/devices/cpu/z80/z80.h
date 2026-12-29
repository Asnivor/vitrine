// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/ (Z80A.cs, Registers.cs, Interrupts.cs,
//               Execute.cs) and CPUs/Z80A/IZ80ALink.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <stdexcept>

namespace vitrine::devices {

// A T-state-stepped Z80: BizHawk's Z80AOpt with its accuracy fixes (Q, MEMPTR, block-repeat flags,
// HALT, EI/DI, IM 0), ported as directly as C++ allows so fixes can move between the two.
//
// Every ExecuteOne() is one T-state. Instructions are queued as micro-operations in cur_instr, with
// BUSRQ/MEMRQ giving the address-bus high byte (or an I/O contention marker) for each cycle, which
// is what a machine needs to apply memory and I/O contention (the Spectrum's ULA).
//
// Link is the machine's bus, called directly (no virtual dispatch). It provides:
//   std::uint8_t FetchMemory(std::uint16_t);   // M1 opcode fetch
//   std::uint8_t ReadMemory(std::uint16_t);
//   void WriteMemory(std::uint16_t, std::uint8_t);
//   std::uint8_t ReadHardware(std::uint16_t);  // IN
//   void WriteHardware(std::uint16_t, std::uint8_t);  // OUT
//   std::uint8_t FetchDB();                    // the data bus during an interrupt acknowledge
//   void OnExecFetch(std::uint16_t);           // before the first byte of each instruction
//   void IRQCallback();
//   void NMICallback();
//   void IRQACKCallback();
// With `kNext`, the processor is the ZX Spectrum Next's Z80N (z80_next.inl), and Link also has:
//   void WriteNextRegister(std::uint8_t, std::uint8_t);  // NEXTREG
//   void OnRetn();                                       // as RETN gives the interrupts back
template <class Link, bool kNext = false>
class Z80 {
public:
  using ushort = std::uint16_t;
  using byte = std::uint8_t;
  static constexpr bool kNextInstructions = kNext;

  // ---- micro-operations ----
  static constexpr ushort IDLE = 0;
  static constexpr ushort OP = 1;
  static constexpr ushort OP_F = 2;  // used for repeating operations
  static constexpr ushort HALT = 3;
  static constexpr ushort RD = 4;
  static constexpr ushort WR = 5;
  static constexpr ushort RD_INC = 6;  // read and increment
  static constexpr ushort WR_INC = 7;  // write and increment
  static constexpr ushort WR_DEC = 8;  // write and decrement (for the stack pointer)
  static constexpr ushort TR = 9;
  static constexpr ushort TR16 = 10;
  static constexpr ushort ADD16 = 11;
  static constexpr ushort ADD8 = 12;
  static constexpr ushort SUB8 = 13;
  static constexpr ushort ADC8 = 14;
  static constexpr ushort SBC8 = 15;
  static constexpr ushort SBC16 = 16;
  static constexpr ushort ADC16 = 17;
  static constexpr ushort INC16 = 18;
  static constexpr ushort INC8 = 19;
  static constexpr ushort DEC16 = 20;
  static constexpr ushort DEC8 = 21;
  static constexpr ushort RLC = 22;
  static constexpr ushort RL = 23;
  static constexpr ushort RRC = 24;
  static constexpr ushort RR = 25;
  static constexpr ushort CPL = 26;
  static constexpr ushort DA = 27;
  static constexpr ushort SCF = 28;
  static constexpr ushort CCF = 29;
  static constexpr ushort AND8 = 30;
  static constexpr ushort XOR8 = 31;
  static constexpr ushort OR8 = 32;
  static constexpr ushort CP8 = 33;
  static constexpr ushort SLA = 34;
  static constexpr ushort SRA = 35;
  static constexpr ushort SRL = 36;
  static constexpr ushort SLL = 37;
  static constexpr ushort BIT = 38;
  static constexpr ushort RES = 39;
  static constexpr ushort SET = 40;
  static constexpr ushort EI = 41;
  static constexpr ushort DI = 42;
  static constexpr ushort EXCH = 43;
  static constexpr ushort EXX = 44;
  static constexpr ushort EXCH_16 = 45;
  static constexpr ushort PREFIX = 46;
  static constexpr ushort PREFETCH = 47;
  static constexpr ushort ASGN = 48;
  static constexpr ushort ADDS = 49;  // signed 16 bit operation used in 2 instructions
  static constexpr ushort INT_MODE = 50;
  static constexpr ushort EI_RETN = 51;
  static constexpr ushort EI_RETI = 52;  // reti has no delay in interrupt enable
  static constexpr ushort OUT = 53;
  static constexpr ushort IN = 54;
  static constexpr ushort NEG = 55;
  static constexpr ushort RRD = 56;
  static constexpr ushort RLD = 57;
  static constexpr ushort SET_FL_LD_R = 58;
  static constexpr ushort SET_FL_CP_R = 59;
  static constexpr ushort SET_FL_IR = 60;
  static constexpr ushort I_BIT = 61;
  static constexpr ushort HL_BIT = 62;
  static constexpr ushort FTCH_DB = 63;
  static constexpr ushort WAIT = 64;  // entered when reading or writing and FlagW is true
  static constexpr ushort RST = 65;
  static constexpr ushort REP_OP_I = 66;
  static constexpr ushort REP_OP_O = 67;
  static constexpr ushort IN_A_N_INC = 68;
  static constexpr ushort RD_INC_TR_PC = 69;  // transfer WZ to PC after read
  static constexpr ushort WR_TR_PC = 70;      // transfer WZ to PC after write
  static constexpr ushort OUT_INC = 71;
  static constexpr ushort IN_INC = 72;
  static constexpr ushort WR_INC_WA = 73;  // A -> W after WR_INC
  static constexpr ushort RD_OP = 74;
  static constexpr ushort IORQ = 75;
  // One internal NOP while halted: a 4 T-state M1 with its refresh, so R steps once.
  static constexpr ushort HALT_NOP = 76;
  // IM 0 with a driven data bus: decode the byte the device supplied during the acknowledge (in Regs[DB]) as the
  // next instruction. Unlike OP_F there is no memory fetch, and neither PC nor R steps: the opcode came from the bus,
  // and the acknowledge's own refresh has already stepped R.
  static constexpr ushort OP_DB = 77;
  static constexpr ushort NEXT_OP = 78; // a step of one of the Z80N's own instructions

  // ---- register indices into Regs ----
  static constexpr ushort PCl = 0;
  static constexpr ushort PCh = 1;
  static constexpr ushort SPl = 2;
  static constexpr ushort SPh = 3;
  static constexpr ushort A = 4;
  static constexpr ushort F = 5;
  static constexpr ushort B = 6;
  static constexpr ushort C = 7;
  static constexpr ushort D = 8;
  static constexpr ushort E = 9;
  static constexpr ushort H = 10;
  static constexpr ushort L = 11;
  static constexpr ushort W = 12;
  static constexpr ushort Z = 13;
  static constexpr ushort Aim = 14;  // RLCA etc., since the Z flag is reset on those
  static constexpr ushort Ixl = 15;
  static constexpr ushort Ixh = 16;
  static constexpr ushort Iyl = 17;
  static constexpr ushort Iyh = 18;
  static constexpr ushort Int = 19;
  static constexpr ushort R = 20;
  static constexpr ushort I = 21;
  static constexpr ushort ZERO = 22;  // always zero, to reuse instructions
  static constexpr ushort ALU = 23;   // temporary arithmetic storage
  static constexpr ushort A_s = 24;
  static constexpr ushort F_s = 25;
  static constexpr ushort B_s = 26;
  static constexpr ushort C_s = 27;
  static constexpr ushort D_s = 28;
  static constexpr ushort E_s = 29;
  static constexpr ushort H_s = 30;
  static constexpr ushort L_s = 31;
  static constexpr ushort DB = 32;
  static constexpr ushort scratch = 33;
  static constexpr ushort IRQ_V = 34;  // IRQ mode 1 vector
  static constexpr ushort NMI_V = 35;  // NMI vector

  // I/O contention markers in BUSRQ/MEMRQ: port accesses must be told apart from memory accesses
  // (the Spectrum contends them differently).
  static constexpr ushort BIO1 = 100;
  static constexpr ushort BIO2 = 101;
  static constexpr ushort BIO3 = 102;
  static constexpr ushort BIO4 = 103;
  static constexpr ushort WIO1 = 105;
  static constexpr ushort WIO2 = 106;
  static constexpr ushort WIO3 = 107;
  static constexpr ushort WIO4 = 108;

  // Prefix sources.
  static constexpr ushort CBpre = 0;
  static constexpr ushort EXTDpre = 1;
  static constexpr ushort IXpre = 2;
  static constexpr ushort IYpre = 3;
  static constexpr ushort IXCBpre = 4;
  static constexpr ushort IYCBpre = 5;
  static constexpr ushort IXYprefetch = 6;

  // A bit of F, readable and assignable like the C# properties (FlagZ = ...; if (FlagC) ...).
  template <unsigned Mask>
  class FlagBit {
  public:
    explicit FlagBit(ushort& f) : f_(f) {}
    FlagBit(const FlagBit&) = delete;
    operator bool() const { return (f_ & Mask) != 0; }
    FlagBit& operator=(bool v) {
      f_ = static_cast<ushort>(v ? (f_ | Mask) : (f_ & ~Mask));
      return *this;
    }
    FlagBit& operator=(const FlagBit& other) { return *this = static_cast<bool>(other); }

  private:
    ushort& f_;
  };

  // PC as one 16-bit value (it lives in Regs as two bytes).
  class PcRef {
  public:
    explicit PcRef(std::array<ushort, 36>& regs) : r_(regs) {}
    PcRef(const PcRef&) = delete;
    PcRef& operator=(const PcRef&) = delete;
    operator ushort() const { return static_cast<ushort>(r_[PCl] | (r_[PCh] << 8)); }
    PcRef& operator=(ushort v) {
      r_[PCl] = static_cast<ushort>(v & 0xFF);
      r_[PCh] = static_cast<ushort>((v >> 8) & 0xFF);
      return *this;
    }
    ushort operator++(int) {
      const ushort old = *this;
      *this = static_cast<ushort>(old + 1);
      return old;
    }

  private:
    std::array<ushort, 36>& r_;
  };

  explicit Z80(Link link) : _link(link) { Reset(); }
  Z80(const Z80&) = delete;
  Z80& operator=(const Z80&) = delete;

  void SetCpuLink(Link link) { _link = link; }
  [[nodiscard]] Link& link() { return _link; }

  void Reset() {
    ResetRegisters();
    ResetInterrupts();
    TotalExecutedCycles = 0;

    PopulateCURINSTR(IDLE, DEC16, F, A, DEC16, SPl, SPh);

    PopulateBUSRQ(0, 0, 0);
    PopulateMEMRQ(0, 0, 0);
    IRQS = 3;
    instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
    NO_prefix = true;
  }

  // The /RESET line on a running machine (its reset or power button): PC, I and R to zero,
  // interrupts off in mode 0, out of HALT, and whatever instruction was under way abandoned, so the
  // next opcode fetch is from &0000. The other registers are left to the caller, and the cycle count
  // runs on (the machine's frame timing depends on it).
  void ResetLine() {
    ResetInterrupts();
    EI_pending = 0;
    halted = false;
    I_skip = false;
    _ldAirJustSetP = false;
    RegPC = 0;
    Regs[I] = 0;
    Regs[R] = 0;
    Q = 0;
    QPrev = 0;
    PopulateCURINSTR(IDLE, IDLE, IDLE);
    PopulateBUSRQ(0, 0, 0);
    PopulateMEMRQ(0, 0, 0);
    IRQS = 3;
    instr_pntr = mem_pntr = bus_pntr = irq_pntr = 0;
    NO_prefix = true;
    CB_prefix = IX_prefix = IY_prefix = IXCB_prefix = IYCB_prefix = EXTD_prefix = false;
  }

  // Replaces what Reset() leaves queued - decrementing AF and SP to their power-on value of &FFFF -
  // with idle cycles of the same length, for a caller that has just loaded every register itself,
  // such as a snapshot loader.
  void DiscardResetSequence() {
    PopulateCURINSTR(IDLE, IDLE, IDLE);
    instr_pntr = 0;
  }

  // ---- interrupts ----
  [[nodiscard]] bool IFF1() const { return iff1; }
  void SetIFF1(bool v) { iff1 = v; }
  [[nodiscard]] bool IFF2() const { return iff2; }
  void SetIFF2(bool v) { iff2 = v; }
  [[nodiscard]] bool NonMaskableInterrupt() const { return nonMaskableInterrupt; }
  // A rising edge latches a pending NMI.
  void SetNonMaskableInterrupt(bool value) {
    if (value && !nonMaskableInterrupt) {
      nonMaskableInterruptPending = true;
    }
    nonMaskableInterrupt = value;
  }
  [[nodiscard]] int InterruptMode() const { return interruptMode; }
  void SetInterruptMode(int value) {
    if (value < 0 || value > 2) {
      throw std::out_of_range("invalid interrupt mode");
    }
    interruptMode = value;
  }
  [[nodiscard]] int EIPending() const { return EI_pending; }
  // An interrupt the system offers now is taken despite an EI just executed (RZX playback does so).
  void ClearEIPending() { EI_pending = 0; }

  [[nodiscard]] ushort reg16(ushort lo, ushort hi) const { return static_cast<ushort>(Regs[lo] | (Regs[hi] << 8)); }
  void set_reg16(ushort lo, ushort hi, ushort value) {
    Regs[lo] = static_cast<ushort>(value & 0xFF);
    Regs[hi] = static_cast<ushort>(value >> 8);
    if (lo == PCl) {
      halted = false; // a program sent somewhere else runs from there: it doesn't sleep on in the HALT that it left
    }
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Z80", 1, [&] {
      ar.sync_array("Regs", std::span(Regs));
      ar.sync("NMI", nonMaskableInterrupt);
      ar.sync("NMIPending", nonMaskableInterruptPending);
      ar.sync("IM", interruptMode);
      ar.sync("IFF1", iff1);
      ar.sync("IFF2", iff2);
      ar.sync("Halted", halted);
      ar.sync("I_skip", I_skip);
      ar.sync("ExecutedCycles", TotalExecutedCycles);
      ar.sync("EI_pending", EI_pending);
      ar.sync("_ldAirJustSetP", _ldAirJustSetP);
      ar.sync("instr_pntr", instr_pntr);
      ar.sync("bus_pntr", bus_pntr);
      ar.sync("mem_pntr", mem_pntr);
      ar.sync("irq_pntr", irq_pntr);
      ar.sync_array("cur_instr", std::span(cur_instr));
      ar.sync_array("BUSRQ", std::span(BUSRQ));
      ar.sync("IRQS", IRQS);
      ar.sync_array("MEMRQ", std::span(MEMRQ));
      ar.sync("opcode", opcode);
      ar.sync("FlagI", FlagI);
      ar.sync("FlagW", FlagW);
      ar.sync("Q", Q);
      ar.sync("QPrev", QPrev);
      ar.sync("NO_prefix", NO_prefix);
      ar.sync("CB_prefix", CB_prefix);
      ar.sync("IX_prefix", IX_prefix);
      ar.sync("IY_prefix", IY_prefix);
      ar.sync("IXCB_prefix", IXCB_prefix);
      ar.sync("IYCB_prefix", IYCB_prefix);
      ar.sync("EXTD_prefix", EXTD_prefix);
      ar.sync("PRE_SRC", PRE_SRC);
    });
  }

  // ---- state ----
  std::array<ushort, 36> Regs{};

  // The Q register: the flags the last instruction left behind, or zero if it left none. Only SCF
  // and CCF can see it (their X and Y flags are ((Q ^ F) | A)). Q accumulates during the current
  // instruction; QPrev is the value latched when it was fetched, which is what SCF and CCF read.
  // Patrik Rak's z80test checks it; the FUSE suite cannot (it runs one instruction from clean).
  ushort Q = 0;
  ushort QPrev = 0;

  bool FlagI = false;  // the INT line
  bool FlagW = false;  // the WAIT line: reads and writes are held while set

  // Places the I/O of OUT (C),r8 on the 3rd microsecond of the instruction rather than the 4th.
  // Off by default; only the Amstrad CPC turns it on (its Gate-Array-clocked CRTC samples /IORQ
  // early: CRTC Compendium 4.4.3).
  bool IoOnThirdMicrosecond = false;

  FlagBit<0x01> FlagC{Regs[F]};
  FlagBit<0x02> FlagN{Regs[F]};
  FlagBit<0x04> FlagP{Regs[F]};
  FlagBit<0x08> Flag3{Regs[F]};
  FlagBit<0x10> FlagH{Regs[F]};
  FlagBit<0x20> Flag5{Regs[F]};
  FlagBit<0x40> FlagZ{Regs[F]};
  FlagBit<0x80> FlagS{Regs[F]};
  PcRef RegPC{Regs};

  std::int64_t TotalExecutedCycles = 0;
  // M1 opcode fetches (R's steps without an interrupt's or NMI's): what an RZX input recording
  // counts its frames in. Only counted; the system clears it and keeps it in its own state.
  std::uint32_t FetchCount = 0;
  // A CMOS Z80 instead of the NMOS one the machines shipped with. It differs in three places: OUT
  // (C),0 writes &FF, SCF and CCF take bits 3 and 5 from A alone (not from Q), and an interrupt
  // taken at the end of LD A,I or LD A,R leaves P/V as IFF2 read. Only RZX playback sets it (old
  // Spectaculator recordings were made with one); the system keeps it in its own state.
  bool Cmos = false;

  ushort PRE_SRC = 0;
  int instr_pntr = 0;
  int bus_pntr = 0;
  int mem_pntr = 0;
  int irq_pntr = 0;
  std::array<ushort, 38> cur_instr{};
  std::array<ushort, 19> BUSRQ{};
  std::array<ushort, 19> MEMRQ{};
  int IRQS = 0;
  byte opcode = 0;
  bool NO_prefix = false, CB_prefix = false, IX_prefix = false, EXTD_prefix = false, IY_prefix = false,
       IXCB_prefix = false, IYCB_prefix = false;
  bool halted = false;
  bool I_skip = false;

  // A trace logger: called with null before each instruction's opcode fetch, and with
  // "====IRQ====" or "====NMI====" as an interrupt is taken.
  std::function<void(const char* event)> TraceCallback;

  // The instruction just completed was LD A,I or LD A,R, which copied IFF2 into P/V.
  bool _ldAirJustSetP = false;

  // non-state scratch
  ushort Ztemp1 = 0, Ztemp2 = 0, Ztemp3 = 0, Ztemp4 = 0;
  ushort src_t = 0, dest_t = 0;
  byte temp_R = 0;

private:
  Link _link;
  bool iff1 = false;
  bool iff2 = false;
  bool nonMaskableInterrupt = false;
  bool nonMaskableInterruptPending = false;
  int interruptMode = 0;
  int EI_pending = 0;

  static constexpr std::array<bool, 256> TableParity = [] {
    std::array<bool, 256> t{};
    for (int i = 0; i < 256; ++i) {
      int bits = 0;
      for (int j = 0; j < 8; ++j) {
        bits += (i >> j) & 1;
      }
      t[static_cast<std::size_t>(i)] = (bits & 1) == 0;
    }
    return t;
  }();

  template <class T>
  static constexpr bool bit_of(T value, int index) {
    return ((static_cast<long long>(value) >> index) & 1) != 0;
  }

  // The next N micro-op operands, in order (C++ leaves argument evaluation order unspecified).
  template <std::size_t N>
  std::array<ushort, N> take() {
    std::array<ushort, N> a;
    for (auto& v : a) {
      v = cur_instr[static_cast<std::size_t>(instr_pntr++)];
    }
    return a;
  }

  void ResetRegisters() {
    Regs.fill(0);
    Regs[IRQ_V] = 0x38;  // the IM 1 vector
    Regs[NMI_V] = 0x66;  // the NMI vector
    FlagI = false;
    FlagW = false;
    Q = 0;
    QPrev = 0;
  }

  void ResetInterrupts() {
    iff1 = false;
    iff2 = false;
    nonMaskableInterrupt = false;
    nonMaskableInterruptPending = false;
    FlagI = false;
    // A reset leaves the Z80 in interrupt mode 0 (Zilog's user manual). Every Spectrum and CPC ROM
    // sets IM 1 early, so only a CPC Plus cartridge, which runs from reset with no firmware, can
    // tell.
    interruptMode = 0;
  }

  void PopulateBUSRQ(ushort d0 = 0, ushort d1 = 0, ushort d2 = 0, ushort d3 = 0, ushort d4 = 0, ushort d5 = 0,
                     ushort d6 = 0, ushort d7 = 0, ushort d8 = 0, ushort d9 = 0, ushort d10 = 0, ushort d11 = 0,
                     ushort d12 = 0, ushort d13 = 0, ushort d14 = 0, ushort d15 = 0, ushort d16 = 0, ushort d17 = 0,
                     ushort d18 = 0) {
    BUSRQ = {d0, d1, d2, d3, d4, d5, d6, d7, d8, d9, d10, d11, d12, d13, d14, d15, d16, d17, d18};
  }

  void PopulateMEMRQ(ushort d0 = 0, ushort d1 = 0, ushort d2 = 0, ushort d3 = 0, ushort d4 = 0, ushort d5 = 0,
                     ushort d6 = 0, ushort d7 = 0, ushort d8 = 0, ushort d9 = 0, ushort d10 = 0, ushort d11 = 0,
                     ushort d12 = 0, ushort d13 = 0, ushort d14 = 0, ushort d15 = 0, ushort d16 = 0, ushort d17 = 0,
                     ushort d18 = 0) {
    MEMRQ = {d0, d1, d2, d3, d4, d5, d6, d7, d8, d9, d10, d11, d12, d13, d14, d15, d16, d17, d18};
  }

  void PopulateCURINSTR(ushort d0 = 0, ushort d1 = 0, ushort d2 = 0, ushort d3 = 0, ushort d4 = 0, ushort d5 = 0,
                        ushort d6 = 0, ushort d7 = 0, ushort d8 = 0, ushort d9 = 0, ushort d10 = 0, ushort d11 = 0,
                        ushort d12 = 0, ushort d13 = 0, ushort d14 = 0, ushort d15 = 0, ushort d16 = 0,
                        ushort d17 = 0, ushort d18 = 0, ushort d19 = 0, ushort d20 = 0, ushort d21 = 0,
                        ushort d22 = 0, ushort d23 = 0, ushort d24 = 0, ushort d25 = 0, ushort d26 = 0,
                        ushort d27 = 0, ushort d28 = 0, ushort d29 = 0, ushort d30 = 0, ushort d31 = 0,
                        ushort d32 = 0, ushort d33 = 0, ushort d34 = 0, ushort d35 = 0, ushort d36 = 0,
                        ushort d37 = 0) {
    cur_instr = {d0,  d1,  d2,  d3,  d4,  d5,  d6,  d7,  d8,  d9,  d10, d11, d12, d13, d14, d15, d16, d17, d18,
                 d19, d20, d21, d22, d23, d24, d25, d26, d27, d28, d29, d30, d31, d32, d33, d34, d35, d36, d37};
  }

// The converted code keeps BizHawk's signatures, some of which have parameters the body ignores.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4100)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif

public:
  // Execute one T-state.
#include "devices/cpu/z80/z80_execute.inl"

private:
#include "devices/cpu/z80/z80_operations.inl"
#include "devices/cpu/z80/z80_tables_direct.inl"
#include "devices/cpu/z80/z80_tables_indirect.inl"
#include "devices/cpu/z80/z80_interrupts.inl"
#include "devices/cpu/z80/z80_next.inl"

public:
#include "devices/cpu/z80/z80_decode.inl"

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
};

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a src/mc6809/mc6809.c, src/mc6809/mc6809_common.c and src/mc680x/mc680x_ops.c
// (XRoar, a Dragon/Tandy CoCo emulator, GPL-3.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A C++ class template over the
// machine's bus (no delegates), the opcode dispatch regrouped by page, savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The Motorola MC6809E, cycle by cycle at the bus: every bus cycle of every instruction, the dummy ones
// included (a "VMA-invalid" cycle reads &FFFF, as the 6809E puts on the bus), so a machine that times each
// cycle (the Dragon's SAM) sees what the chip does. The undocumented opcodes behave as measured on the chip
// (XRoar's sources: Ciaran Anscomb's "Illegal Op-codes" of 1994, David Banks's and David Flamand's
// undocumented-behaviour studies): page 2 and 3 prefixes falling through to the unprefixed instruction,
// NEG/LSR/DEC/CLR duplicates (the illegal DEC sets C, the illegal CLR leaves C), NGC, the immediate stores,
// the extra ANDCC, the shift-CC op &18, RESET (&3E), XADDD/XADDU and the HCF lock-ups.
//
// Link provides, each call one bus cycle:
//
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   void instruction_start(std::uint16_t pc);           // before each instruction's opcode fetch
//   void interrupt_taken(std::uint16_t vector);         // as a vector is fetched (reset, NMI, FIRQ, IRQ, SWIs)
//
// The interrupt lines (nmi, firq, irq, halt) are inputs the machine sets between cycles; they are sampled on
// every bus cycle as the chip does (the latch of the last cycle of an instruction decides what is taken).
template <class Link>
class M6809 {
public:
  static constexpr std::uint16_t kVecReset = 0xFFFE, kVecNmi = 0xFFFC, kVecSwi = 0xFFFA, kVecIrq = 0xFFF8,
                                 kVecFirq = 0xFFF6, kVecSwi2 = 0xFFF4, kVecSwi3 = 0xFFF2;
  static constexpr std::uint8_t CC_E = 0x80, CC_F = 0x40, CC_H = 0x20, CC_I = 0x10, CC_N = 0x08, CC_Z = 0x04,
                                CC_V = 0x02, CC_C = 0x01;

  // Where the chip is in its flow chart (the data sheet's figure 14).
  enum class State : std::uint8_t {
    LabelA,
    Sync,
    DispatchIrq,
    LabelB,
    Reset,
    ResetCheckHalt,
    NextInstruction,
    CwaiCheckHalt,
    SyncCheckHalt,
    Hcf,
  };

  explicit M6809(Link& link) : link_(link) { reset(); }

  // ---- the registers ----
  std::uint8_t A = 0, B = 0, DP = 0, CC = 0;
  std::uint16_t X = 0, Y = 0, U = 0, S = 0, PC = 0;
  [[nodiscard]] std::uint16_t d() const { return static_cast<std::uint16_t>((A << 8) | B); }
  void set_d(unsigned v) {
    A = static_cast<std::uint8_t>(v >> 8);
    B = static_cast<std::uint8_t>(v);
  }

  // ---- the lines ----
  bool halt = false, nmi = false, firq = false, irq = false;

  // The RESET line: the sequence runs from the next step (registers other than DP and CC keep their values).
  void reset() {
    halt = nmi = false;
    nmi_armed_ = false;
    nmi_latch_ = nmi_active_ = false;
    firq = firq_latch_ = firq_active_ = false;
    irq = irq_latch_ = irq_active_ = false;
    state_ = State::Reset;
  }
  // Power on: every register cleared (measured: almost always zero), then the reset sequence.
  void power_on() {
    A = B = DP = CC = 0;
    X = Y = U = S = PC = 0;
    page_ = 0;
    reset();
  }

  [[nodiscard]] State state() const { return state_; }
  // Whether the bus cycle under way moves data (not an opcode fetch, not a dead cycle): a debugger's Read and Write
  // watchpoints.
  [[nodiscard]] bool data_cycle() const { return !opcode_fetch_ && !dead_cycle_; }
  // At an instruction boundary (the next step fetches an opcode or takes an interrupt).
  [[nodiscard]] bool at_boundary() const { return state_ == State::LabelA || state_ == State::LabelB; }

  // Waiting in SYNC: the real one's pins say so (BA high, BS low).
  [[nodiscard]] bool in_sync() const { return state_ == State::Sync || state_ == State::SyncCheckHalt; }

  // One pass of the flow chart: a whole instruction, an interrupt's entry, or one cycle of waiting (SYNC,
  // CWAI, HALT, a lock-up).
  void step();

  void sync_state(emu::StateArchive& ar) {
    ar.section("M6809", 1, [&] {
      ar.sync("a", A);
      ar.sync("b", B);
      ar.sync("dp", DP);
      ar.sync("cc", CC);
      ar.sync("x", X);
      ar.sync("y", Y);
      ar.sync("u", U);
      ar.sync("s", S);
      ar.sync("pc", PC);
      ar.sync("halt", halt);
      ar.sync("nmi", nmi);
      ar.sync("firq", firq);
      ar.sync("irq", irq);
      ar.sync("state", state_);
      ar.sync("page", page_);
      ar.sync("nmi_armed", nmi_armed_);
      ar.sync("nmi_latch", nmi_latch_);
      ar.sync("firq_latch", firq_latch_);
      ar.sync("irq_latch", irq_latch_);
      ar.sync("nmi_active", nmi_active_);
      ar.sync("firq_active", firq_active_);
      ar.sync("irq_active", irq_active_);
    });
  }

private:
  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t a) {
    nmi_latch_ = nmi_latch_ || (nmi_armed_ && nmi);
    firq_latch_ = firq;
    irq_latch_ = irq;
    return link_.read(a);
  }
  std::uint16_t fetch_word(std::uint16_t a) {
    const unsigned v = fetch(a);
    return static_cast<std::uint16_t>((v << 8) | fetch(static_cast<std::uint16_t>(a + 1)));
  }
  void store(std::uint16_t a, std::uint8_t v) {
    nmi_latch_ = nmi_latch_ || (nmi_armed_ && nmi);
    firq_latch_ = firq;
    irq_latch_ = irq;
    link_.write(a, v);
  }
  void peek(std::uint16_t a) { (void)fetch(a); }
  void nvma() {
    dead_cycle_ = true;
    (void)fetch(0xFFFF);
    dead_cycle_ = false;
  }

  void push_s_byte(unsigned v) { store(--S, static_cast<std::uint8_t>(v)); }
  void push_s_word(unsigned v) {
    store(--S, static_cast<std::uint8_t>(v));
    store(--S, static_cast<std::uint8_t>(v >> 8));
  }
  std::uint8_t pull_s_byte() { return fetch(S++); }
  std::uint16_t pull_s_word() {
    const unsigned v = fetch(S++);
    return static_cast<std::uint16_t>((v << 8) | fetch(S++));
  }
  void push_u_byte(unsigned v) { store(--U, static_cast<std::uint8_t>(v)); }
  void push_u_word(unsigned v) {
    store(--U, static_cast<std::uint8_t>(v));
    store(--U, static_cast<std::uint8_t>(v >> 8));
  }
  std::uint8_t pull_u_byte() { return fetch(U++); }
  std::uint16_t pull_u_word() {
    const unsigned v = fetch(U++);
    return static_cast<std::uint16_t>((v << 8) | fetch(U++));
  }

  // ---- operands ----
  std::uint8_t byte_immediate() { return fetch(PC++); }
  std::uint16_t word_immediate() {
    const unsigned v = fetch(PC++);
    return static_cast<std::uint16_t>((v << 8) | fetch(PC++));
  }
  std::uint16_t ea_direct() {
    const unsigned ea = (DP << 8) | fetch(PC++);
    nvma();
    return static_cast<std::uint16_t>(ea);
  }
  std::uint16_t ea_extended() {
    const unsigned ea = fetch_word(PC);
    PC = static_cast<std::uint16_t>(PC + 2);
    nvma();
    return static_cast<std::uint16_t>(ea);
  }
  std::uint16_t ea_indexed();
  std::uint8_t operand8(unsigned mode) {  // 0 immediate, 1 direct, 2 indexed, 3 extended
    switch (mode & 3) {
    case 0: return byte_immediate();
    case 1: return fetch(ea_direct());
    case 2: return fetch(ea_indexed());
    default: return fetch(ea_extended());
    }
  }
  std::uint16_t operand16(unsigned mode) {
    switch (mode & 3) {
    case 0: return word_immediate();
    case 1: return fetch_word(ea_direct());
    case 2: return fetch_word(ea_indexed());
    default: return fetch_word(ea_extended());
    }
  }
  static std::uint16_t sex5(unsigned v) { return static_cast<std::uint16_t>((v & 0x0F) - (v & 0x10)); }
  static std::uint16_t sex8(unsigned v) {
    return static_cast<std::uint16_t>(static_cast<std::int16_t>(static_cast<std::int8_t>(static_cast<std::uint8_t>(v))));
  }

  // ---- condition codes ----
  void clr(std::uint8_t mask) { CC = static_cast<std::uint8_t>(CC & ~mask); }
  void set_z8(unsigned r) { CC |= ((r & 0xFF) == 0) ? CC_Z : 0; }
  void set_z16(unsigned r) { CC |= ((r & 0xFFFF) == 0) ? CC_Z : 0; }
  void set_n8(unsigned r) { CC |= static_cast<std::uint8_t>((r >> 4) & CC_N); }
  void set_n16(unsigned r) { CC |= static_cast<std::uint8_t>((r >> 12) & CC_N); }
  void set_h(unsigned a, unsigned b, unsigned r) { CC |= static_cast<std::uint8_t>(((a ^ b ^ r) << 1) & CC_H); }
  void set_c8(unsigned r) { CC |= static_cast<std::uint8_t>((r >> 8) & CC_C); }
  void set_c16(unsigned r) { CC |= static_cast<std::uint8_t>((r >> 16) & CC_C); }
  void set_v8(unsigned a, unsigned b, unsigned r) { CC |= static_cast<std::uint8_t>(((a ^ b ^ r ^ (r >> 1)) >> 6) & CC_V); }
  void set_v16(unsigned a, unsigned b, unsigned r) { CC |= static_cast<std::uint8_t>(((a ^ b ^ r ^ (r >> 1)) >> 14) & CC_V); }
  void set_nz8(unsigned r) { set_n8(r); set_z8(r); }
  void set_nz16(unsigned r) { set_n16(r); set_z16(r); }
  void set_nzc8(unsigned r) { set_n8(r); set_z8(r); set_c8(r); }
  void set_nzvc8(unsigned a, unsigned b, unsigned r) { set_n8(r); set_z8(r); set_v8(a, b, r); set_c8(r); }
  void set_nzvc16(unsigned a, unsigned b, unsigned r) { set_n16(r); set_z16(r); set_v16(a, b, r); set_c16(r); }
  static constexpr std::uint8_t NZV = CC_N | CC_Z | CC_V, NZVC = CC_N | CC_Z | CC_V | CC_C;

  // ---- the ALU ----
  std::uint8_t op_neg(unsigned in) {
    const unsigned out = ~in + 1;
    clr(NZVC);
    set_nzvc8(0, in, out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_ngc(unsigned in) {  // illegal: NEG with carry clear, COM with it set
    const unsigned out = ~in + (~CC & 1);
    clr(NZVC);
    set_nzvc8(0, in, out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_com(unsigned in) {
    const unsigned out = ~in;
    clr(NZV);
    set_nz8(out);
    CC |= CC_C;
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_lsr(unsigned in) {
    const unsigned out = (in >> 1) | ((in & 1) << 8);
    clr(CC_N | CC_Z | CC_C);
    set_nzc8(out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_ror(unsigned in) {
    const unsigned inx = in | ((CC & 1u) << 8);
    const unsigned out = (inx >> 1) | ((inx & 1) << 8);
    clr(CC_N | CC_Z | CC_C);
    set_nzc8(out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_asr(unsigned in) {
    const unsigned inx = in | ((in & 0x80) << 1);
    const unsigned out = (inx >> 1) | ((inx & 1) << 8);
    clr(CC_N | CC_Z | CC_C);
    set_nzc8(out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_lsl(unsigned in) {
    const unsigned out = in << 1;
    clr(NZVC);
    set_nzvc8(in, in, out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_rol(unsigned in) {
    const unsigned out = (in << 1) | (CC & 1u);
    clr(NZVC);
    set_nzvc8(in, in, out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_dec(unsigned in) {
    const unsigned out = in - 1;
    clr(NZV);
    set_nz8(out);
    if ((out & 0xFF) == 0x7F) CC |= CC_V;
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_xdec(unsigned in) {  // illegal DEC: sets C too [hoglet67]
    const unsigned out = in - 1;
    clr(NZVC);
    set_nz8(out);
    if ((out & 0xFF) == 0x7F) CC |= CC_V;
    if (in == 0) CC |= CC_C;
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_inc(unsigned in) {
    const unsigned out = in + 1;
    clr(NZV);
    set_nz8(out);
    if ((out & 0xFF) == 0x80) CC |= CC_V;
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_tst(unsigned in) {
    clr(NZV);
    set_nz8(in);
    return static_cast<std::uint8_t>(in);
  }
  std::uint8_t op_clr() {
    clr(CC_N | CC_V | CC_C);
    CC |= CC_Z;
    return 0;
  }
  std::uint8_t op_xclr() {  // illegal CLR: C unchanged [hoglet67]
    clr(NZV);
    CC |= CC_Z;
    return 0;
  }
  std::uint8_t op_daa(unsigned in) {
    unsigned add = 0;
    if ((in & 0x0F) >= 0x0A || (CC & CC_H)) add |= 0x06;
    if (in >= 0x90 && (in & 0x0F) >= 0x0A) add |= 0x60;
    if (in >= 0xA0 || (CC & CC_C)) add |= 0x60;
    const unsigned out = in + add;
    clr(NZV);  // C not cleared, only set
    set_nzc8(out);
    CC |= static_cast<std::uint8_t>(((out >> 6) ^ (static_cast<unsigned>(CC) << 1)) & CC_V);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_sub(unsigned a, unsigned b) {
    const unsigned out = a - b;
    clr(NZVC);
    set_nzvc8(a, b, out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_sbc(unsigned a, unsigned b) {
    const unsigned out = a - b - (CC & CC_C);
    clr(NZVC);
    set_nzvc8(a, b, out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_and(unsigned a, unsigned b) {
    const unsigned out = a & b;
    clr(NZV);
    set_nz8(out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_ld(unsigned b) {
    clr(NZV);
    set_nz8(b);
    return static_cast<std::uint8_t>(b);
  }
  std::uint8_t op_eor(unsigned a, unsigned b) {
    const unsigned out = a ^ b;
    clr(NZV);
    set_nz8(out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_adc(unsigned a, unsigned b) {
    const unsigned out = a + b + (CC & CC_C);
    clr(CC_H | NZVC);
    set_nzvc8(a, b, out);
    set_h(a, b, out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_or(unsigned a, unsigned b) {
    const unsigned out = a | b;
    clr(NZV);
    set_nz8(out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_add(unsigned a, unsigned b) {
    const unsigned out = a + b;
    clr(CC_H | NZVC);
    set_nzvc8(a, b, out);
    set_h(a, b, out);
    return static_cast<std::uint8_t>(out);
  }
  std::uint8_t op_discard(unsigned a) {  // illegal: the operand is dropped, N set
    clr(NZV);
    CC |= CC_N;
    return static_cast<std::uint8_t>(a);
  }
  std::uint16_t op_sub16(unsigned a, unsigned b) {
    const unsigned out = a - b;
    clr(NZVC);
    set_nzvc16(a, b, out);
    return static_cast<std::uint16_t>(out);
  }
  std::uint16_t op_add16(unsigned a, unsigned b) {
    const unsigned out = a + b;
    clr(NZVC);
    set_nzvc16(a, b, out);
    return static_cast<std::uint16_t>(out);
  }
  std::uint16_t op_ld16(unsigned b) {
    clr(NZV);
    set_nz16(b);
    return static_cast<std::uint16_t>(b);
  }
  [[nodiscard]] bool branch_condition(unsigned op) const {
    bool cond;
    const bool invert = (op & 1) != 0;
    switch ((op >> 1) & 7) {
    default:
    case 0: cond = true; break;                                     // BRA, !BRN
    case 1: cond = (CC & (CC_Z | CC_C)) == 0; break;                // BHI, !BLS
    case 2: cond = (CC & CC_C) == 0; break;                         // BCC, !BCS
    case 3: cond = (CC & CC_Z) == 0; break;                         // BNE, !BEQ
    case 4: cond = (CC & CC_V) == 0; break;                         // BVC, !BVS
    case 5: cond = (CC & CC_N) == 0; break;                         // BPL, !BMI
    case 6: cond = ((CC ^ (CC << 2)) & CC_N) == 0; break;           // BGE, !BLT
    case 7: cond = ((CC & (CC_N | CC_Z)) ^ ((CC & CC_V) << 2)) == 0; break;  // BGT, !BLE
    }
    return cond != invert;
  }

  // ---- interrupts ----
  void push_irq_registers() {
    nvma();
    push_s_word(PC);
    push_s_word(U);
    push_s_word(Y);
    push_s_word(X);
    push_s_byte(DP);
    push_s_byte(B);
    push_s_byte(A);
    push_s_byte(CC);
  }
  void push_firq_registers() {
    nvma();
    push_s_word(PC);
    push_s_byte(CC);
  }
  void stack_irq_registers() {
    CC |= CC_E;
    push_irq_registers();
  }
  void stack_firq_registers() {
    clr(CC_E);
    push_firq_registers();
  }
  void take_interrupt(std::uint8_t mask, std::uint16_t vec) {
    CC |= mask;
    nvma();
    link_.interrupt_taken(vec);
    PC = fetch_word(vec);
    state_ = State::LabelA;
    nvma();
  }

  // Each register by its TFR/EXG code: the 8-bit ones read as &FF00 | r (CC and DP as both bytes).
  [[nodiscard]] std::uint16_t tfr_read(unsigned code) const {
    switch (code) {
    case 0x0: return d();
    case 0x1: return X;
    case 0x2: return Y;
    case 0x3: return U;
    case 0x4: return S;
    case 0x5: return PC;
    case 0x8: return static_cast<std::uint16_t>(A | 0xFF00);
    case 0x9: return static_cast<std::uint16_t>(B | 0xFF00);
    case 0xA: return static_cast<std::uint16_t>((CC << 8) | CC);
    case 0xB: return static_cast<std::uint16_t>((DP << 8) | DP);
    default: return 0xFFFF;
    }
  }
  void tfr_write(unsigned code, std::uint16_t v) {
    switch (code) {
    case 0x0: set_d(v); break;
    case 0x1: X = v; break;
    case 0x2: Y = v; break;
    case 0x3: U = v; break;
    case 0x4: S = v; nmi_armed_ = true; break;
    case 0x5: PC = v; break;
    case 0x8: A = static_cast<std::uint8_t>(v); break;
    case 0x9: B = static_cast<std::uint8_t>(v); break;
    case 0xA: CC = static_cast<std::uint8_t>(v); break;
    case 0xB: DP = static_cast<std::uint8_t>(v); break;
    default: break;
    }
  }
  // what EXG reads back from the destination: the 8-bit registers as &FF00 | r
  [[nodiscard]] std::uint16_t exg_read(unsigned code) const {
    switch (code) {
    case 0xA: return static_cast<std::uint16_t>(CC | 0xFF00);
    case 0xB: return static_cast<std::uint16_t>(DP | 0xFF00);
    default: return tfr_read(code);
    }
  }

  // Runs the instruction `op` (its page in bits 8-9): false when it left the flow chart elsewhere (the
  // instruction's end isn't the usual one: a prefix, SYNC, CWAI, a software interrupt).
  bool execute(unsigned op);
  void rmw(unsigned op);

  Link& link_;
  State state_ = State::Reset;
  std::uint16_t page_ = 0;  // 0, &200 or &300
  bool opcode_fetch_ = false, dead_cycle_ = false;  // (for data_cycle(); not state: false between cycles)
  bool nmi_armed_ = false;
  bool nmi_latch_ = false, firq_latch_ = false, irq_latch_ = false;
  bool nmi_active_ = false, firq_active_ = false, irq_active_ = false;
};

// ---- the flow chart ----

template <class Link>
void M6809<Link>::step() {
  switch (state_) {
  case State::Reset:
    DP = 0;
    CC |= CC_F | CC_I;
    nmi_armed_ = false;
    nmi = false;
    nmi_active_ = false;
    firq_active_ = false;
    irq_active_ = false;
    state_ = State::ResetCheckHalt;
    [[fallthrough]];
  case State::ResetCheckHalt:
    if (!halt) {
      take_interrupt(0, kVecReset);
    } else {
      nvma();
    }
    return;

  case State::LabelA:
    if (halt) {
      nvma();
      return;
    }
    state_ = State::LabelB;
    [[fallthrough]];
  case State::LabelB:
    if (nmi_active_) {
      peek(PC);
      peek(PC);
      stack_irq_registers();
      state_ = State::DispatchIrq;
    } else if ((CC & CC_F) == 0 && firq_active_) {
      peek(PC);
      peek(PC);
      stack_firq_registers();
      state_ = State::DispatchIrq;
    } else if ((CC & CC_I) == 0 && irq_active_) {
      peek(PC);
      peek(PC);
      stack_irq_registers();
      state_ = State::DispatchIrq;
    } else {
      state_ = State::NextInstruction;
      page_ = 0;
      link_.instruction_start(PC);
    }
    return;

  case State::DispatchIrq:
    if (nmi_active_) {
      nmi_active_ = nmi = nmi_latch_ = false;
      take_interrupt(CC_F | CC_I, kVecNmi);
    } else if ((CC & CC_F) == 0 && firq_active_) {
      take_interrupt(CC_F | CC_I, kVecFirq);
    } else if ((CC & CC_I) == 0 && irq_active_) {
      take_interrupt(CC_I, kVecIrq);
    } else {
      state_ = State::CwaiCheckHalt;
    }
    return;

  case State::CwaiCheckHalt:
    nmi_active_ = nmi_latch_;
    firq_active_ = firq_latch_;
    irq_active_ = irq_latch_;
    nvma();
    if (!halt) {
      state_ = State::DispatchIrq;
    }
    return;

  case State::Sync:
    nmi_active_ = nmi_latch_;
    firq_active_ = firq_latch_;
    irq_active_ = irq_latch_;
    nvma();
    if (nmi_active_ || firq_active_ || irq_active_) {
      nvma();
      state_ = State::LabelB;
      return;
    }
    if (halt) {
      state_ = State::SyncCheckHalt;
    }
    return;

  case State::SyncCheckHalt:
    nvma();
    if (!halt) {
      state_ = State::Sync;
    }
    return;

  case State::NextInstruction: {
    opcode_fetch_ = true;
    const unsigned op = byte_immediate() | page_;
    opcode_fetch_ = false;
    state_ = State::LabelA;
    if (!execute(op)) {
      return;
    }
    break;
  }

  case State::Hcf:
    nvma();
    return;
  }

  nmi_active_ = nmi_latch_;
  firq_active_ = firq_latch_;
  irq_active_ = irq_latch_;
}

// Indexed addressing (with the illegal postbytes' timings from [dfffffff]).
template <class Link>
std::uint16_t M6809<Link>::ea_indexed() {
  unsigned ea;
  std::uint16_t reg;
  const unsigned postbyte = byte_immediate();
  switch ((postbyte >> 5) & 3) {
  case 0: reg = X; break;
  case 1: reg = Y; break;
  case 2: reg = U; break;
  default: reg = S; break;
  }
  if ((postbyte & 0x80) == 0) {
    peek(PC);
    nvma();
    return static_cast<std::uint16_t>(reg + sex5(postbyte & 0x1F));
  }
  switch (postbyte & 0x0F) {
  default:
  case 0x00: ea = reg; reg = static_cast<std::uint16_t>(reg + 1); peek(PC); nvma(); nvma(); break;
  case 0x01: ea = reg; reg = static_cast<std::uint16_t>(reg + 2); peek(PC); nvma(); nvma(); nvma(); break;
  case 0x02: reg = static_cast<std::uint16_t>(reg - 1); ea = reg; peek(PC); nvma(); nvma(); break;
  case 0x03: reg = static_cast<std::uint16_t>(reg - 2); ea = reg; peek(PC); nvma(); nvma(); nvma(); break;
  case 0x04: ea = reg; peek(PC); break;
  case 0x05: ea = static_cast<std::uint16_t>(reg + sex8(B)); peek(PC); nvma(); break;
  case 0x07:  // illegal
  case 0x06: ea = static_cast<std::uint16_t>(reg + sex8(A)); peek(PC); nvma(); break;
  case 0x08: ea = byte_immediate(); ea = static_cast<std::uint16_t>(sex8(ea) + reg); nvma(); break;
  case 0x09: ea = word_immediate(); ea = static_cast<std::uint16_t>(ea + reg); nvma(); nvma(); nvma(); break;
  case 0x0A: ea = PC | 0xFF; peek(PC); nvma(); nvma(); nvma(); break;
  case 0x0B: ea = static_cast<std::uint16_t>(reg + d()); peek(PC); peek(static_cast<std::uint16_t>(PC + 1)); nvma(); nvma(); nvma(); break;
  case 0x0C: ea = byte_immediate(); ea = static_cast<std::uint16_t>(sex8(ea) + PC); nvma(); break;
  case 0x0D: ea = word_immediate(); ea = static_cast<std::uint16_t>(ea + PC); peek(PC); nvma(); nvma(); nvma(); break;
  case 0x0E: peek(PC); ea = 0xFFFF; nvma(); nvma(); nvma(); nvma(); break;  // illegal
  case 0x0F: ea = word_immediate(); nvma(); break;
  }
  if ((postbyte & 0x10) != 0) {
    ea = fetch_word(static_cast<std::uint16_t>(ea));
    nvma();
  }
  switch ((postbyte >> 5) & 3) {
  case 0: X = reg; break;
  case 1: Y = reg; break;
  case 2: U = reg; break;
  default:
    nmi_armed_ = nmi_armed_ || (S != reg);
    S = reg;
    break;
  }
  return static_cast<std::uint16_t>(ea);
}

// The read-modify-write group: &00-&0F direct, &40-&4F A, &50-&5F B, &60-&6F indexed, &70-&7F extended
// (the JMPs at &x E are elsewhere).
template <class Link>
void M6809<Link>::rmw(unsigned op) {
  std::uint16_t ea = 0;
  unsigned v = 0;
  const unsigned mode = (op >> 4) & 0xF;
  switch (mode) {
  case 0x0: ea = ea_direct(); v = fetch(ea); break;
  case 0x4: v = A; break;
  case 0x5: v = B; break;
  case 0x6: ea = ea_indexed(); v = fetch(ea); break;
  case 0x7: ea = ea_extended(); v = fetch(ea); break;
  default: break;
  }
  switch (op & 0xF) {
  case 0x1:  // NEG illegal
  case 0x0: v = op_neg(v); break;
  case 0x2: v = op_ngc(v); break;  // NGC (illegal)
  case 0x3: v = op_com(v); break;
  case 0x5:  // LSR illegal
  case 0x4: v = op_lsr(v); break;
  case 0x6: v = op_ror(v); break;
  case 0x7: v = op_asr(v); break;
  case 0x8: v = op_lsl(v); break;
  case 0x9: v = op_rol(v); break;
  case 0xA: v = op_dec(v); break;
  case 0xB: v = op_xdec(v); break;  // DEC illegal [hoglet67]
  case 0xC: v = op_inc(v); break;
  case 0xD: v = op_tst(v); break;
  case 0xE: v = op_xclr(); break;  // CLRA, CLRB illegal [hoglet67]
  default: v = op_clr(); break;
  }
  switch (mode) {
  case 0x4:
    A = static_cast<std::uint8_t>(v);
    peek(PC);
    break;
  case 0x5:
    B = static_cast<std::uint8_t>(v);
    peek(PC);
    break;
  default:
    nvma();
    if ((op & 0xF) == 0xD) {
      nvma();  // TST
    } else {
      store(ea, static_cast<std::uint8_t>(v));
    }
    break;
  }
}

template <class Link>
bool M6809<Link>::execute(unsigned op) {
  const unsigned page = op >> 8;  // 0, 2 or 3
  const unsigned o = op & 0xFF;
  const unsigned hi = o >> 4, lo = o & 0xF;

  if (hi <= 0x7 && hi != 0x1 && hi != 0x2 && hi != 0x3) {
    if (lo == 0xE && (hi == 0x0 || hi == 0x6 || hi == 0x7)) {
      // JMP direct, indexed, extended (all pages)
      switch (hi) {
      case 0x0: PC = ea_direct(); break;
      case 0x6: PC = ea_indexed(); break;
      default: PC = ea_extended(); break;
      }
    } else {
      rmw(o);
    }
    return true;
  }

  switch (o) {
  case 0x10:  // page 2 (a prefix after a prefix keeps the first's page)
    state_ = State::NextInstruction;
    page_ = page == 0 ? 0x200 : static_cast<std::uint16_t>(page << 8);
    return false;
  case 0x11:  // page 3
    state_ = State::NextInstruction;
    page_ = page == 0 ? 0x300 : static_cast<std::uint16_t>(page << 8);
    return false;
  case 0x12:  // NOP
  case 0x1B:  // NOP (illegal)
    peek(PC);
    return true;
  case 0x13:  // SYNC
    peek(PC);
    state_ = State::Sync;
    return false;
  case 0x14:
  case 0x15:
  case 0xCD:  // HCF (illegal): the CPU locks up
    state_ = State::Hcf;
    return true;
  case 0x16: {  // LBRA
    const std::uint16_t rel = word_immediate();
    PC = static_cast<std::uint16_t>(PC + rel);
    nvma();
    nvma();
    return true;
  }
  case 0x17: {  // LBSR
    std::uint16_t ea = word_immediate();
    ea = static_cast<std::uint16_t>(ea + PC);
    nvma();
    nvma();
    nvma();
    nvma();
    push_s_word(PC);
    PC = ea;
    return true;
  }
  case 0x18: {  // shift CC with mask (illegal) [hoglet67]
    const unsigned data = fetch(PC);
    CC = static_cast<std::uint8_t>((CC & data) << 1);
    CC |= static_cast<std::uint8_t>((CC >> 2) & 0x02);
    nvma();
    return true;
  }
  case 0x19:  // DAA
    A = op_daa(A);
    peek(PC);
    return true;
  case 0x1A:  // ORCC
    CC |= byte_immediate();
    peek(PC);
    return true;
  case 0x1C:  // ANDCC
    CC &= byte_immediate();
    peek(PC);
    return true;
  case 0x1D:  // SEX
    set_d(sex8(B));
    clr(CC_N | CC_Z);
    set_nz16(d());
    peek(PC);
    return true;
  case 0x1E: {  // EXG
    const unsigned post = byte_immediate();
    const std::uint16_t t1 = tfr_read(post >> 4);
    const std::uint16_t t2 = exg_read(post & 0xF);
    tfr_write(post & 0xF, t1);
    tfr_write(post >> 4, t2);
    for (int i = 0; i < 6; ++i) nvma();
    return true;
  }
  case 0x1F: {  // TFR
    const unsigned post = byte_immediate();
    tfr_write(post & 0xF, tfr_read(post >> 4));
    for (int i = 0; i < 4; ++i) nvma();
    return true;
  }
  default: break;
  }

  if (hi == 0x2) {
    if (page == 0) {  // short branches
      const std::uint16_t rel = sex8(byte_immediate());
      nvma();
      if (branch_condition(o)) PC = static_cast<std::uint16_t>(PC + rel);
      return true;
    }
    if (page == 2) {  // long branches
      const std::uint16_t rel = word_immediate();
      if (branch_condition(o)) {
        PC = static_cast<std::uint16_t>(PC + rel);
        nvma();
      }
      nvma();
      return true;
    }
    nvma();  // page 3: illegal
    return true;
  }

  switch (o) {
  case 0x30:
  case 0x31:
  case 0x32:
  case 0x33: {  // LEAX, LEAY, LEAS, LEAU (page 0 only)
    if (page != 0) {
      nvma();
      return true;
    }
    const std::uint16_t ea = ea_indexed();
    if ((o & 2) == 0) {
      clr(CC_Z);
      set_z16(ea);
    }
    switch (o & 3) {
    case 0: X = ea; break;
    case 1: Y = ea; break;
    case 2: S = ea; nmi_armed_ = true; break;
    default: U = ea; break;
    }
    nvma();
    return true;
  }
  case 0x34: {  // PSHS
    const unsigned post = byte_immediate();
    nvma();
    nvma();
    peek(S);
    if (post & 0x80) push_s_word(PC);
    if (post & 0x40) push_s_word(U);
    if (post & 0x20) push_s_word(Y);
    if (post & 0x10) push_s_word(X);
    if (post & 0x08) push_s_byte(DP);
    if (post & 0x04) push_s_byte(B);
    if (post & 0x02) push_s_byte(A);
    if (post & 0x01) push_s_byte(CC);
    nmi_armed_ = true;
    return true;
  }
  case 0x35: {  // PULS
    const unsigned post = byte_immediate();
    nvma();
    nvma();
    if (post & 0x01) CC = pull_s_byte();
    if (post & 0x02) A = pull_s_byte();
    if (post & 0x04) B = pull_s_byte();
    if (post & 0x08) DP = pull_s_byte();
    if (post & 0x10) X = pull_s_word();
    if (post & 0x20) Y = pull_s_word();
    if (post & 0x40) U = pull_s_word();
    if (post & 0x80) PC = pull_s_word();
    peek(S);
    nmi_armed_ = true;
    return true;
  }
  case 0x36: {  // PSHU
    const unsigned post = byte_immediate();
    nvma();
    nvma();
    peek(U);
    if (post & 0x80) push_u_word(PC);
    if (post & 0x40) push_u_word(S);
    if (post & 0x20) push_u_word(Y);
    if (post & 0x10) push_u_word(X);
    if (post & 0x08) push_u_byte(DP);
    if (post & 0x04) push_u_byte(B);
    if (post & 0x02) push_u_byte(A);
    if (post & 0x01) push_u_byte(CC);
    return true;
  }
  case 0x37: {  // PULU
    const unsigned post = byte_immediate();
    nvma();
    nvma();
    if (post & 0x01) CC = pull_u_byte();
    if (post & 0x02) A = pull_u_byte();
    if (post & 0x04) B = pull_u_byte();
    if (post & 0x08) DP = pull_u_byte();
    if (post & 0x10) X = pull_u_word();
    if (post & 0x20) Y = pull_u_word();
    if (post & 0x40) {
      S = pull_u_word();
      nmi_armed_ = true;
    }
    if (post & 0x80) PC = pull_u_word();
    peek(U);
    return true;
  }
  case 0x38:  // ANDCC (illegal): one cycle more than &1C
    CC &= byte_immediate();
    peek(PC);
    nvma();
    return true;
  case 0x39:  // RTS
    peek(PC);
    PC = pull_s_word();
    nvma();
    return true;
  case 0x3A:  // ABX
    X = static_cast<std::uint16_t>(X + B);
    peek(PC);
    nvma();
    return true;
  case 0x3B:  // RTI
    peek(PC);
    CC = pull_s_byte();
    if (CC & CC_E) {
      A = pull_s_byte();
      B = pull_s_byte();
      DP = pull_s_byte();
      X = pull_s_word();
      Y = pull_s_word();
      U = pull_s_word();
      PC = pull_s_word();
    } else {
      PC = pull_s_word();
    }
    nmi_armed_ = true;
    peek(S);
    return true;
  case 0x3C:  // CWAI
    CC &= byte_immediate();
    peek(PC);
    nvma();
    stack_irq_registers();
    nvma();
    state_ = State::DispatchIrq;
    return true;
  case 0x3D: {  // MUL
    const unsigned t = static_cast<unsigned>(A) * B;
    set_d(t);
    clr(CC_Z | CC_C);
    set_z16(t);
    if (t & 0x80) CC |= CC_C;
    peek(PC);
    for (int i = 0; i < 9; ++i) nvma();
    return true;
  }
  case 0x3E:
    peek(PC);
    push_irq_registers();
    if (page == 0) {
      take_interrupt(0, kVecReset);  // RESET (illegal): NMI not disarmed, F and I not set [hoglet67]
    } else if (page == 2) {
      take_interrupt(0, kVecSwi2);   // &103E: SWI2 without E
    } else {
      take_interrupt(0, kVecFirq);   // &113E: FIRQ (illegal) [hoglet67]
    }
    return false;
  case 0x3F:
    peek(PC);
    stack_irq_registers();
    if (page == 0) {
      take_interrupt(CC_F | CC_I, kVecSwi);
    } else if (page == 2) {
      take_interrupt(0, kVecSwi2);
    } else {
      take_interrupt(0, kVecSwi3);
    }
    return false;
  default: break;
  }

  if (hi >= 0x8) {
    const unsigned mode = hi & 3;
    const bool bside = (o & 0x40) != 0;
    // the 8-bit arithmetic (and the illegal immediate "store" of &87 and &C7: the operand dropped)
    if (lo <= 0xB && lo != 0x3 && (lo != 0x7 || mode == 0)) {
      const unsigned b = operand8(mode);
      unsigned a = bside ? B : A;
      switch (lo) {
      case 0x0: a = op_sub(a, b); break;
      case 0x1: (void)op_sub(a, b); break;  // CMP
      case 0x2: a = op_sbc(a, b); break;
      case 0x4: a = op_and(a, b); break;
      case 0x5: (void)op_and(a, b); break;  // BIT
      case 0x6: a = op_ld(b); break;
      case 0x7: a = op_discard(a); break;
      case 0x8: a = op_eor(a, b); break;
      case 0x9: a = op_adc(a, b); break;
      case 0xA: a = op_or(a, b); break;
      default: a = op_add(a, b); break;
      }
      if (bside) {
        B = static_cast<std::uint8_t>(a);
      } else {
        A = static_cast<std::uint8_t>(a);
      }
      return true;
    }
    if (lo == 0x7) {  // STA, STB (direct, indexed, extended)
      std::uint16_t ea;
      switch (mode) {
      case 1: ea = ea_direct(); break;
      case 2: ea = ea_indexed(); break;
      default: ea = ea_extended(); break;
      }
      const std::uint8_t v = bside ? B : A;
      store(ea, v);
      clr(NZV);
      set_nz8(v);
      return true;
    }
    if (lo == 0x3) {
      const unsigned b = operand16(mode);
      if (page == 0) {  // SUBD, ADDD
        set_d(bside ? op_add16(d(), b) : op_sub16(d(), b));
      } else if (!bside) {  // CMPD, CMPU
        (void)op_sub16(page == 2 ? d() : U, b);
      } else {  // XADDD, XADDU (illegal) [hoglet67]: the flags of an add, nothing kept
        (void)op_add16(page == 2 ? d() : (U | 0xFF00u), b);
      }
      nvma();
      return true;
    }
    if (lo == 0xC && !bside) {  // CMPX, CMPY, CMPS
      const unsigned b = operand16(mode);
      (void)op_sub16(page == 0 ? X : page == 2 ? Y : S, b);
      nvma();
      return true;
    }
    if (lo == 0xD && !bside) {
      if (mode == 0) {
        if (page != 0) {  // &108D, &118D: LBRA (darrena)
          const std::uint16_t rel = word_immediate();
          PC = static_cast<std::uint16_t>(PC + rel);
          nvma();
          nvma();
          return true;
        }
        std::uint16_t ea = sex8(byte_immediate());  // BSR
        ea = static_cast<std::uint16_t>(ea + PC);
        nvma();
        nvma();
        nvma();
        push_s_word(PC);
        PC = ea;
        return true;
      }
      std::uint16_t ea;  // JSR (all pages)
      switch (mode) {
      case 1: ea = ea_direct(); break;
      case 2: ea = ea_indexed(); break;
      default: ea = ea_extended(); break;
      }
      peek(ea);
      nvma();
      push_s_word(PC);
      PC = ea;
      return true;
    }
    if (lo == 0xF && mode == 0) {  // STX, STU immediate (illegal): only part working
      const unsigned v = bside ? U : X;
      (void)fetch(PC);
      ++PC;
      store(PC, static_cast<std::uint8_t>(v));
      ++PC;
      clr(NZV);
      CC |= CC_N;
      return true;
    }
    // 16-bit loads and stores: LDD/STD page 0 only; LDX/LDU/STX/STU page 0, LDY/LDS/STY/STS page 2
    const bool load = lo == 0xC || lo == 0xE;
    const bool store16 = lo == 0xD || lo == 0xF;
    if ((load || store16) && page != 3 && !(lo <= 0xD && page != 0) && !(lo == 0xC && !bside)) {
      if (load) {
        const std::uint16_t v = op_ld16(operand16(mode));
        if (lo == 0xC) {
          set_d(v);
        } else if (!bside) {
          if (page == 0) X = v; else Y = v;
        } else {
          if (page == 0) {
            U = v;
          } else {
            S = v;
            nmi_armed_ = true;
          }
        }
        return true;
      }
      std::uint16_t ea;
      switch (mode) {
      case 1: ea = ea_direct(); break;
      case 2: ea = ea_indexed(); break;
      default: ea = ea_extended(); break;
      }
      std::uint16_t v;
      if (lo == 0xD) {
        v = d();
      } else if (!bside) {
        v = page == 0 ? X : Y;
      } else {
        v = page == 0 ? U : S;
      }
      clr(NZV);
      set_nz16(v);
      store(ea, static_cast<std::uint8_t>(v >> 8));
      store(static_cast<std::uint16_t>(ea + 1), static_cast<std::uint8_t>(v));
      return true;
    }
  }

  nvma();  // an illegal instruction: one dead cycle
  return true;
}

} // namespace vitrine::devices

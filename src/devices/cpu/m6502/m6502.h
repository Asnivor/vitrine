// SPDX-License-Identifier: Zlib AND GPL-3.0-or-later
// Copyright (c) 2018 Andre Weissflog
// Derived from: floooh/chips @ 7ef8776f63 m6502.h (the cycle-stepped 6502), zlib licence:
//
//   This software is provided 'as-is', without any express or implied warranty. In no event will the
//   authors be held liable for any damages arising from the use of this software. Permission is
//   granted to anyone to use this software for any purpose, including commercial applications, and
//   to alter it and redistribute it freely, subject to the following restrictions:
//   1. The origin of this software must not be misrepresented; you must not claim that you wrote the
//      original software. If you use this software in a product, an acknowledgment in the product
//      documentation would be appreciated but is not required.
//   2. Altered source versions must be plainly marked as such, and must not be misrepresented as
//      being the original software.
//   3. This notice may not be removed or altered from any source distribution.
//
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Altered from the
// original: a C++ class template over the machine's bus, the 65C12 (CMOS) decoder added, savestates.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

enum class M6502Variant : int {
  Nmos6502,   // the NMOS 6502 / 6502A (the BBC Model A, B and B+), its undocumented opcodes included
  Cmos65C12,  // the 65C12 (the BBC Master): the 65SC02's instructions, its own timings, no bit opcodes
  Nmos6509,   // the MOS 6509 (the Commodore CBM-II): a 6502 with the two bank registers at $0000/$0001
  Wdc65C02,   // WDC's W65C02S (the Commander X16): the 65C12 with the bit instructions, WAI and STP
  Ricoh2A03,  // the processor in Ricoh's 2A03 and 2A07 (the Famicom): the NMOS 6502 without its decimal mode
  Rockwell65C02 // the 65C12 with the bit instructions, without WAI and STP (the Atari Lynx II)
};

// A cycle-stepped 6502. Every tick() is one clock: the decoder works out this cycle's bus access (one
// switch case per instruction cycle, floooh's design) and the machine performs it through Link, which
// is called directly (no virtual dispatch). Link provides:
//
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//
// The 6509 variant (Nmos6509) needs a 20-bit Link instead:
//
//   std::uint8_t read20(std::uint32_t physical_address);
//   void write20(std::uint32_t physical_address, std::uint8_t value);
//
// Its bank registers are at logical $0000 (the execution bank, bank_i) and $0001 (the bank for the
// (zp),Y loads and stores, bank_y); every other access uses bank_i. Reading $0000/$0001 returns the
// register (its upper four bits set); writing writes the old bank and then loads the register (MAME's m6509).
//
// sync() is true on an opcode fetch, while Link::read runs for it. The interrupt lines are pins: IRQ is
// level-sensitive, NMI edge-triggered; RES starts the reset sequence at the next instruction. RDY held
// on a read cycle freezes the CPU on that cycle (the read repeats).
template <class Link>
class M6502 {
public:
  // ---- the pins (floooh's mask) ----
  static constexpr std::uint64_t M6502_RW = 1ULL << 24;
  static constexpr std::uint64_t M6502_SYNC = 1ULL << 25;
  static constexpr std::uint64_t M6502_IRQ = 1ULL << 26;
  static constexpr std::uint64_t M6502_NMI = 1ULL << 27;
  static constexpr std::uint64_t M6502_RDY = 1ULL << 28;
  static constexpr std::uint64_t M6502_RES = 1ULL << 30;
  // ---- the status flags ----
  static constexpr std::uint8_t M6502_CF = 1 << 0, M6502_ZF = 1 << 1, M6502_IF = 1 << 2, M6502_DF = 1 << 3,
                                M6502_BF = 1 << 4, M6502_XF = 1 << 5, M6502_VF = 1 << 6, M6502_NF = 1 << 7;

  M6502(Link& link, M6502Variant variant)
      : link_(link), cmos_(variant == M6502Variant::Cmos65C12 || variant == M6502Variant::Wdc65C02 ||
                          variant == M6502Variant::Rockwell65C02),
        is_6509_(variant == M6502Variant::Nmos6509),
        bit_instructions_(variant == M6502Variant::Wdc65C02 || variant == M6502Variant::Rockwell65C02),
        waits_and_stops_(variant == M6502Variant::Wdc65C02),
        decimal_(variant != M6502Variant::Ricoh2A03) {
    power_on();
  }

  // Power-on: the registers cleared and the reset sequence to come (7 cycles, then the vector at &FFFC).
  void power_on() {
    IR = PC = AD = 0;
    A = X = Y = S = 0;
    P = M6502_ZF;
    irq_pip = 0;
    nmi_pip = 0;
    brk_flags = 0;
    no_poll_ = false;
    so_ = true;
    bank_i_ = bank_y_ = 0x0F;
    access_bank_y_ = false;
    pins_ = last_pins_ = M6502_RW | M6502_SYNC | M6502_RES;
  }

  // One clock.
  void tick() {
    decode();
    access();
  }
  // A clock in two halves, for a machine that holds the CPU between them (the BBC's 1 MHz bus stretches
  // the cycle after the address is out): decode() works out this cycle's access, address() and
  // writing() show it, and access() performs it through Link.
  void decode() { pins_ = cmos_ ? step_cmos(pins_) : step_nmos(pins_); }
  void access() {
    const auto address = static_cast<std::uint16_t>(pins_ & 0xFFFF);
    if (is_6509_) {
      access_6509(address);
      ++cycles;
      return;
    }
    if constexpr (requires(Link& l, std::uint16_t a, std::uint8_t v) {
                    l.read(a);
                    l.write(a, v);
                  }) {
      if ((pins_ & M6502_RW) != 0) {
        const std::uint8_t value = link_.read(address);
        pins_ = (pins_ & ~0xFF0000ULL) | (static_cast<std::uint64_t>(value) << 16);
      } else {
        link_.write(address, static_cast<std::uint8_t>(pins_ >> 16));
      }
    }
    ++cycles;
  }

  // ---- the lines ----
  void set_irq(bool on) { pins_ = on ? (pins_ | M6502_IRQ) : (pins_ & ~M6502_IRQ); }
  void set_nmi(bool on) { pins_ = on ? (pins_ | M6502_NMI) : (pins_ & ~M6502_NMI); }
  // The SO (set overflow) pin, active low: its falling edge sets V. The 1541 wires its byte-ready line
  // here, and its DOS waits on BVC. (floooh has no SO; the chip samples it each cycle, so the edge
  // takes effect at once.)
  void set_so(bool level) {
    if (so_ && !level) {
      P |= M6502_VF;
    }
    so_ = level;
  }
  void set_rdy(bool on) { pins_ = on ? (pins_ | M6502_RDY) : (pins_ & ~M6502_RDY); }
  // ANE's "magic" constant, which differs between chips (A = (A | magic) & X & imm): $EE as Harte's tests and the
  // BBC have it; the C64's 6510 is $EF (VICE x64sc), $EE when a RDY stall held the immediate's fetch.
  void set_ane_magic(std::uint8_t magic) { ane_magic_ = magic; }
  // A RDY stall holds the interrupt pipeline still, an interrupt seen during it counting one cycle when the CPU
  // goes on (VICE's model of the 6510 under the VIC-II's DMA), rather than every held cycle (floooh's).
  void set_stall_credit(bool on) { stall_credit_ = on; }
  // The RES line: the reset sequence starts at the next instruction (the registers keep their values,
  // as on the chip; S drops by three). On the 6509 it also returns both bank registers to bank 15 (the
  // system ROM), as MAME's device_reset does.
  void reset() {
    if (is_6509_) {
      bank_i_ = bank_y_ = 0x0F;
    }
    pins_ |= M6502_RES;
  }
  // RES pulled at once (a reset switch): the instruction in progress is abandoned and the reset sequence
  // starts on the next clock.
  void reset_now() {
    if (is_6509_) {
      bank_i_ = bank_y_ = 0x0F;
    }
    pins_ |= M6502_SYNC | M6502_RES | M6502_RW;
  }

  // ---- the bus as it stands (after tick: this cycle's access) ----
  [[nodiscard]] bool sync() const { return (pins_ & M6502_SYNC) != 0; }
  [[nodiscard]] bool rdy_pin() const { return (pins_ & M6502_RDY) != 0; }
  [[nodiscard]] bool writing() const { return (pins_ & M6502_RW) == 0; }
  [[nodiscard]] std::uint16_t address() const { return static_cast<std::uint16_t>(pins_ & 0xFFFF); }
  [[nodiscard]] std::uint8_t data() const { return static_cast<std::uint8_t>(pins_ >> 16); }
  [[nodiscard]] bool cmos() const { return cmos_; }
  [[nodiscard]] bool is_6509() const { return is_6509_; }
  // The 6509's bank registers (0x0F after reset); 0x0F on the other variants.
  [[nodiscard]] std::uint8_t bank_i() const { return bank_i_; }
  [[nodiscard]] std::uint8_t bank_y() const { return bank_y_; }
  void set_bank_i(std::uint8_t value) { bank_i_ = static_cast<std::uint8_t>(value & 0x0F); }
  void set_bank_y(std::uint8_t value) { bank_y_ = static_cast<std::uint8_t>(value & 0x0F); }
  // After the decode that began an instruction: true if it is an interrupt's sequence (IRQ or NMI)
  // rather than the opcode fetched.
  [[nodiscard]] bool interrupting() const { return (brk_flags & (M6502_BRK_IRQ | M6502_BRK_NMI)) != 0; }

  // Whether this cycle's access reads an interrupt's or the reset's vector: the CMOS parts' VPB pin, active.
  [[nodiscard]] bool vector_pull() const { return IR == 5 || IR == 6; }

  // Start executing at `pc` (tools and tests): as if the opcode there had just been fetched.
  void jump(std::uint16_t pc, std::uint8_t opcode) {
    pins_ = (pins_ & ~(0xFFFFFFULL | M6502_RES)) | M6502_SYNC | M6502_RW | pc | (static_cast<std::uint64_t>(opcode) << 16);
    PC = pc;
  }
  // The address of the instruction being run (PC moves on as its operands are read).
  [[nodiscard]] std::uint16_t instruction_pc() const { return instruction_pc_; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("M6502", is_6509_ ? 7 : 6, [&] {
      ar.sync("IR", IR);
      ar.sync("PC", PC);
      ar.sync("AD", AD);
      ar.sync("A", A);
      ar.sync("X", X);
      ar.sync("Y", Y);
      ar.sync("S", S);
      ar.sync("P", P);
      ar.sync("Pins", pins_);
      ar.sync("LastPins", last_pins_);
      ar.sync("IrqPip", irq_pip);
      ar.sync("NmiPip", nmi_pip);
      ar.sync("BrkFlags", brk_flags);
      ar.sync("NoPoll", no_poll_);
      ar.sync("So", so_);
      ar.sync("InstructionPC", instruction_pc_);
      ar.sync("Cycles", cycles);
      if (ar.section_version() >= 4) {
        ar.sync("StallStep", stall_step_);
        ar.sync("Stalled", stalled_);
      }
      if (ar.section_version() >= 5) {
        ar.sync("HeldRead", held_read_);
        ar.sync("IrqCredited", irq_credited_);
      }
      if (ar.section_version() >= 6) {
        ar.sync("CreditCheck", credit_check_);
      }
      if (ar.section_version() >= 7) {
        ar.sync("BankI", bank_i_);
        ar.sync("BankY", bank_y_);
        ar.sync("AccessBankY", access_bank_y_);
      } else if (ar.is_reading()) {
        bank_i_ = bank_y_ = 0x0F;
        access_bank_y_ = false;
      }
    });
  }

  // ---- the registers (public: debuggers, snapshots and tests) ----
  std::uint16_t IR = 0;  // the instruction register: opcode << 3 | cycle
  std::uint16_t PC = 0;
  std::uint16_t AD = 0;  // ADL/ADH, the internal address latch
  std::uint8_t A = 0, X = 0, Y = 0, S = 0, P = 0;
  std::uint64_t cycles = 0;

private:
  static constexpr std::uint8_t M6502_BRK_IRQ = 1 << 0;
  static constexpr std::uint8_t M6502_BRK_NMI = 1 << 1;
  static constexpr std::uint8_t M6502_BRK_RESET = 1 << 2;

  // ---- the ALU (floooh's, with MAME's decimal mode) ----
  void nz(std::uint8_t v) { P = static_cast<std::uint8_t>((P & ~(M6502_NF | M6502_ZF)) | (v != 0 ? (v & M6502_NF) : M6502_ZF)); }

  void adc(std::uint8_t val) {
    if (decimal_ && (P & M6502_DF) != 0) {
      const int c = (P & M6502_CF) != 0 ? 1 : 0;
      P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_VF | M6502_ZF | M6502_CF));
      int al = (A & 0x0F) + (val & 0x0F) + c;
      if (al > 9) {
        al += 6;
      }
      int ah = (A >> 4) + (val >> 4) + (al > 0x0F ? 1 : 0);
      if (static_cast<std::uint8_t>(A + val + c) == 0) {
        P |= M6502_ZF;
      } else if ((ah & 0x08) != 0) {
        P |= M6502_NF;
      }
      if ((~(A ^ val) & (A ^ (ah << 4)) & 0x80) != 0) {
        P |= M6502_VF;
      }
      if (ah > 9) {
        ah += 6;
      }
      if (ah > 15) {
        P |= M6502_CF;
      }
      A = static_cast<std::uint8_t>((ah << 4) | (al & 0x0F));
    } else {
      adc_binary(val);
    }
  }

  void adc_binary(std::uint8_t val) {
    const int sum = A + val + ((P & M6502_CF) != 0 ? 1 : 0);
    P &= static_cast<std::uint8_t>(~(M6502_VF | M6502_CF));
    nz(static_cast<std::uint8_t>(sum));
    if ((~(A ^ val) & (A ^ sum) & 0x80) != 0) {
      P |= M6502_VF;
    }
    if ((sum & 0xFF00) != 0) {
      P |= M6502_CF;
    }
    A = static_cast<std::uint8_t>(sum);
  }

  void sbc(std::uint8_t val) {
    if (decimal_ && (P & M6502_DF) != 0) {
      const int c = (P & M6502_CF) != 0 ? 0 : 1;
      P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_VF | M6502_ZF | M6502_CF));
      const int diff = A - val - c;
      auto al = static_cast<std::uint8_t>((A & 0x0F) - (val & 0x0F) - c);
      if (static_cast<std::int8_t>(al) < 0) {
        al = static_cast<std::uint8_t>(al - 6);
      }
      auto ah = static_cast<std::uint8_t>((A >> 4) - (val >> 4) - (static_cast<std::int8_t>(al) < 0 ? 1 : 0));
      if (static_cast<std::uint8_t>(diff) == 0) {
        P |= M6502_ZF;
      } else if ((diff & 0x80) != 0) {
        P |= M6502_NF;
      }
      if (((A ^ val) & (A ^ diff) & 0x80) != 0) {
        P |= M6502_VF;
      }
      if ((diff & 0xFF00) == 0) {
        P |= M6502_CF;
      }
      if ((ah & 0x80) != 0) {
        ah = static_cast<std::uint8_t>(ah - 6);
      }
      A = static_cast<std::uint8_t>((ah << 4) | (al & 0x0F));
    } else {
      sbc_binary(val);
    }
  }

  void sbc_binary(std::uint8_t val) {
    const int diff = A - val - ((P & M6502_CF) != 0 ? 0 : 1);
    P &= static_cast<std::uint8_t>(~(M6502_VF | M6502_CF));
    nz(static_cast<std::uint8_t>(diff));
    if (((A ^ val) & (A ^ diff) & 0x80) != 0) {
      P |= M6502_VF;
    }
    if ((diff & 0xFF00) == 0) {
      P |= M6502_CF;
    }
    A = static_cast<std::uint8_t>(diff);
  }

  // The CMOS decimal mode: the result corrected, N and Z taken from it (Bruce Clark's sequences); V
  // and C as the NMOS part's.
  void adc_cmos(std::uint8_t val) {
    if ((P & M6502_DF) == 0) {
      adc_binary(val);
      return;
    }
    const int c = (P & M6502_CF) != 0 ? 1 : 0;
    int al = (A & 0x0F) + (val & 0x0F) + c;
    if (al >= 0x0A) {
      al = ((al + 0x06) & 0x0F) + 0x10;
    }
    int sum = (A & 0xF0) + (val & 0xF0) + al;
    // V: from the signed sum before the high nibble's correction
    const int signed_sum = static_cast<std::int8_t>(A & 0xF0) + static_cast<std::int8_t>(val & 0xF0) + al;
    if (sum >= 0xA0) {
      sum += 0x60;
    }
    P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_VF | M6502_ZF | M6502_CF));
    if (signed_sum < -128 || signed_sum > 127) {
      P |= M6502_VF;
    }
    if (sum >= 0x100) {
      P |= M6502_CF;
    }
    A = static_cast<std::uint8_t>(sum);
    nz(A);
  }

  void sbc_cmos(std::uint8_t val) {
    if ((P & M6502_DF) == 0) {
      sbc_binary(val);
      return;
    }
    const int c = (P & M6502_CF) != 0 ? 1 : 0;
    // C and V as in binary
    const int binary = A - val - (1 - c);
    P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_VF | M6502_ZF | M6502_CF));
    if (((A ^ val) & (A ^ binary) & 0x80) != 0) {
      P |= M6502_VF;
    }
    if ((binary & 0xFF00) == 0) {
      P |= M6502_CF;
    }
    const int al = (A & 0x0F) - (val & 0x0F) + c - 1;
    int result = A - val + c - 1;
    if (result < 0) {
      result -= 0x60;
    }
    if (al < 0) {
      result -= 0x06;
    }
    A = static_cast<std::uint8_t>(result);
    nz(A);
  }

  void cmp(std::uint8_t r, std::uint8_t v) {
    const int t = r - v;
    nz(static_cast<std::uint8_t>(t));
    P = static_cast<std::uint8_t>((P & ~M6502_CF) | ((t & 0xFF00) != 0 ? 0 : M6502_CF));
  }
  std::uint8_t asl(std::uint8_t v) {
    const auto r = static_cast<std::uint8_t>(v << 1);
    nz(r);
    P = static_cast<std::uint8_t>((P & ~M6502_CF) | ((v & 0x80) != 0 ? M6502_CF : 0));
    return r;
  }
  std::uint8_t lsr(std::uint8_t v) {
    const auto r = static_cast<std::uint8_t>(v >> 1);
    nz(r);
    P = static_cast<std::uint8_t>((P & ~M6502_CF) | ((v & 0x01) != 0 ? M6502_CF : 0));
    return r;
  }
  std::uint8_t rol(std::uint8_t v) {
    const bool carry = (P & M6502_CF) != 0;
    P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_ZF | M6502_CF));
    if ((v & 0x80) != 0) {
      P |= M6502_CF;
    }
    v = static_cast<std::uint8_t>((v << 1) | (carry ? 1 : 0));
    nz(v);
    return v;
  }
  std::uint8_t ror(std::uint8_t v) {
    const bool carry = (P & M6502_CF) != 0;
    P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_ZF | M6502_CF));
    if ((v & 1) != 0) {
      P |= M6502_CF;
    }
    v = static_cast<std::uint8_t>((v >> 1) | (carry ? 0x80 : 0));
    nz(v);
    return v;
  }
  void bit(std::uint8_t v) {
    P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_VF | M6502_ZF));
    if ((A & v) == 0) {
      P |= M6502_ZF;
    }
    P |= static_cast<std::uint8_t>(v & (M6502_NF | M6502_VF));
  }
  // undocumented ARR: the Lorenz suite tests it (MAME's)
  void arr() {
    const bool c = (P & M6502_CF) != 0;
    if (decimal_ && (P & M6502_DF) != 0) {
      P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_VF | M6502_ZF | M6502_CF));
      auto a = static_cast<std::uint8_t>((A >> 1) | (c ? 0x80 : 0));
      nz(a);
      if (((a ^ A) & 0x40) != 0) {
        P |= M6502_VF;
      }
      if ((A & 0xF) >= 5) {
        a = static_cast<std::uint8_t>(((a + 6) & 0xF) | (a & 0xF0));
      }
      if ((A & 0xF0) >= 0x50) {
        a = static_cast<std::uint8_t>(a + 0x60);
        P |= M6502_CF;
      }
      A = a;
    } else {
      P &= static_cast<std::uint8_t>(~(M6502_NF | M6502_VF | M6502_ZF | M6502_CF));
      A = static_cast<std::uint8_t>((A >> 1) | (c ? 0x80 : 0));
      nz(A);
      if ((A & 0x40) != 0) {
        P |= M6502_VF | M6502_CF;
      }
      if ((A & 0x20) != 0) {
        P ^= M6502_VF;
      }
    }
  }
  // The undocumented SH* stores (SHA, SHX, SHY, SHS): `reg` ANDed with the base address's high byte plus one,
  // stored at the indexed address, except that a page crossed puts the value in the address's high byte. If RDY
  // held the dummy read just before the write (the C64's VIC taking the bus), the AND drops out: the value is
  // `reg` itself (VICE's and the "No More Secrets" description; VICE's CPU/sha, shxy and shs tests).
  [[nodiscard]] std::uint8_t sh_value(std::uint8_t reg, std::uint16_t base, int write_step) const {
    return stall_step_ == write_step ? reg : static_cast<std::uint8_t>(reg & ((base >> 8) + 1));
  }
  // (a page crossed takes `reg & (H + 1)` as the high byte even when DMA dropped the AND from the value: VICE x64sc)
  [[nodiscard]] static std::uint16_t sh_address(std::uint16_t base, std::uint8_t index, std::uint8_t reg) {
    const auto a = static_cast<std::uint16_t>(base + index);
    const auto anded = static_cast<std::uint8_t>(reg & ((base >> 8) + 1));
    return (base & 0xFF) + index > 0xFF ? static_cast<std::uint16_t>((a & 0xFF) | anded << 8) : a;
  }
  // undocumented SBX: (A & X) - v into X, compared as CMP does
  void sbx(std::uint8_t v) {
    const int t = (A & X) - v;
    nz(static_cast<std::uint8_t>(t));
    P = static_cast<std::uint8_t>((P & ~M6502_CF) | ((t & 0xFF00) == 0 ? M6502_CF : 0));
    X = static_cast<std::uint8_t>(t);
  }

  // Whether the read now waiting is a taken branch's third cycle (its dummy read) with the target in the same page:
  // a conditional branch (or the 65C12's BRA) between its operand and its last step.
  [[nodiscard]] bool taken_branch_dummy_read() const {
    const auto op = static_cast<std::uint8_t>(IR >> 3);
    return (IR & 7) == 2 && ((op & 0x1F) == 0x10 || op == 0x80) && (AD & 0xFF00) == (PC & 0xFF00);
  }

  // The interrupt and instruction-start logic that runs before each cycle's decode (floooh's).
  bool begin_cycle(std::uint64_t& pins) {
    // (and in the cycle a RDY hold ends, whatever the pins: the release is that cycle's, not that of the next cycle
    // with one of these pins active, which may be an IRQ's first)
    if (stalled_ || credit_check_ || (pins & (M6502_SYNC | M6502_IRQ | M6502_NMI | M6502_RDY | M6502_RES)) != 0) {
      // The credit below stands for the IRQ being seen a cycle later, so it holds only if the I flag still lets it
      // through in that cycle: a PLP or SEI whose last cycle ends the hold has set I by then (x64sc on irqdma test 6:
      // a PLP held by sprite DMA, the IRQ arriving as it ends, waits out the CLI after it and the next instruction)
      if (credit_check_) {
        credit_check_ = false;
        if ((P & M6502_IF) != 0) {
          irq_pip &= static_cast<std::uint16_t>(~0x100u);
        }
      }
      // NMI is edge-triggered
      const bool nmi_edge = ((pins & (pins ^ last_pins_)) & M6502_NMI) != 0;
      if (nmi_edge) {
        nmi_pip |= 0x100;
      }
      // IRQ is level-triggered. A CLI or SEI whose second cycle RDY holds has changed I for the hold: an IRQ seen
      // during a held CLI is taken straight after it, and one seen during a held SEI is not (VICE x64sc's steal
      // rules for CLI and SEI; irqdma test 6 on the real C64)
      bool i_flag = (P & M6502_IF) != 0;
      if (stall_credit_ && (pins & (M6502_RW | M6502_RDY)) == (M6502_RW | M6502_RDY)) {
        if (IR == ((0x58 << 3) | 1)) {
          i_flag = false;
        } else if (IR == ((0x78 << 3) | 1)) {
          i_flag = true;
        }
      }
      if ((pins & M6502_IRQ) != 0 && !i_flag) {
        irq_pip |= 0x100;
      }
      // RDY is only checked on read cycles
      if ((pins & (M6502_RW | M6502_RDY)) == (M6502_RW | M6502_RDY)) {
        last_pins_ = pins;
        if (!stall_credit_) {
          irq_pip <<= 1;
        } else if ((pins & M6502_SYNC) != 0 || taken_branch_dummy_read() || IR == ((0x78 << 3) | 1)) {
          // an opcode fetch held: the interrupt is decided as at its first attempt (the pipeline stands still).
          // So is a taken branch's dummy read within its page: the branch doesn't poll at its end, so an IRQ that
          // comes during the hold waits out the next instruction too (x64sc on VICE's irqdma test 5). And so is an
          // SEI's second cycle: an IRQ seen before the hold is still taken after the SEI, one seen during it not
          // (irqdma test 6)
          stalled_ = true;
        } else {
          // another read held: time passes for the interrupt
          irq_pip <<= 1;
          stalled_ = true;
          held_read_ = true;
        }
        stall_step_ = static_cast<std::uint8_t>(IR & 7);  // the step waiting on this read
        return false;
      }
      if (stalled_) {
        // Released (VICE's rule, maincpu_steal_cycles: stolen cycles add at most one to an interrupt's delay). After
        // a held read other than an opcode fetch, an IRQ that came in the hold's last cycle waits one cycle more,
        // once for each time its line goes active (matching x64sc on every IRQ of VICE's irqdma test 1). An NMI seen
        // while held has waited one cycle; one whose edge comes as the hold ends has not (x64sc on irqdma's NMI test).
        stalled_ = false;
        if (held_read_ && (irq_pip & 0x100) != 0 && (irq_pip & 0x200) == 0 && !irq_credited_) {
          irq_pip = static_cast<std::uint16_t>((irq_pip >> 1) | 0x100);
          irq_credited_ = true;
          credit_check_ = true;
        }
        held_read_ = false;
        if (!nmi_edge && (nmi_pip & 0x100) != 0 && (nmi_pip & ~0x1FFu) == 0) {
          nmi_pip |= 0x200;
        }
      }
      if ((pins & M6502_IRQ) == 0) {
        irq_credited_ = false;
      }
      if ((pins & M6502_SYNC) != 0) {
        IR = static_cast<std::uint16_t>(static_cast<std::uint8_t>(pins >> 16) << 3);
        instruction_pc_ = PC;
        stall_step_ = 0xFF;
        pins &= ~M6502_SYNC;
        // IRQ must be active through the whole cycle before SYNC; NMI's edge may come in any cycle
        // before it; RES takes effect as soon as it is seen. After a one-cycle NOP (the 65C12's undefined
        // ones) there is no poll: what is pending waits a further instruction, the NMI's edge kept.
        const bool poll = !no_poll_;
        no_poll_ = false;
        if (poll && (irq_pip & 0x400) != 0) {
          brk_flags |= M6502_BRK_IRQ;
        }
        // (any edge old enough, however long ago: a latched edge stays pending until it is taken. floooh
        // looks only 2-7 cycles back, so an edge seen in the fetch cycle before a 7-cycle instruction
        // has shifted past by the next fetch and is lost: the BBC's DFS hung when a disc byte's NMI came
        // just before an INC abs,X in the MOS's interrupt handler)
        if (poll && (nmi_pip & ~0x3FFu) != 0) {
          brk_flags |= M6502_BRK_NMI;
        }
        if ((pins & M6502_RES) != 0) {
          brk_flags |= M6502_BRK_RESET;
        }
        irq_pip &= 0x3FF;
        if (poll) {
          nmi_pip &= 0x3FF;
        }
        // an interrupt or reset forces a BRK
        if (brk_flags != 0) {
          IR = 0;
          P &= static_cast<std::uint8_t>(~M6502_BF);
          pins &= ~M6502_RES;
        } else {
          PC++;
        }
      }
    }
    return true;
  }

  void end_cycle(std::uint64_t pins) {
    last_pins_ = pins;
    irq_pip <<= 1;
    nmi_pip <<= 1;
    // an edge old enough to be taken stays so, however long it waits (through a run of the 65C12's
    // one-cycle NOPs, which don't poll): held at the window's top rather than shifted out
    if ((nmi_pip & ~0x3FFu) != 0) {
      nmi_pip = (nmi_pip & 0x3FFu) | 0x8000u;
    }
  }

// the decoder's macros (floooh's, renamed)
#define M6502_SA(addr) pins = (pins & ~0xFFFFULL) | ((addr) & 0xFFFFULL)
#define M6502_GA() static_cast<std::uint16_t>(pins & 0xFFFFULL)
#define M6502_SAD(addr, data) \
  pins = (pins & ~0xFFFFFFULL) | ((static_cast<std::uint64_t>((data) & 0xFF) << 16) & 0xFF0000ULL) | ((addr) & 0xFFFFULL)
#define M6502_FETCH() \
  M6502_SA(PC);       \
  M6502_ON(M6502_SYNC);
#define M6502_SD(data) pins = (pins & ~0xFF0000ULL) | ((static_cast<std::uint64_t>((data) & 0xFF) << 16) & 0xFF0000ULL)
#define M6502_GD() static_cast<std::uint8_t>((pins & 0xFF0000ULL) >> 16)
#define M6502_ON(m) pins |= (m)
#define M6502_OFF(m) pins &= ~(m)
#define M6502_RD() M6502_ON(M6502_RW);
#define M6502_WR() M6502_OFF(M6502_RW);
#define M6502_NZ(v) nz(static_cast<std::uint8_t>(v))

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4244 4242 4245)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif

  void access_6509(std::uint16_t address) {
    // The two special opcodes (LDA/STA (zp),Y) access bank_y on their final cycles; everything else,
    // including their pointer fetches and the opcode fetch, goes through bank_i. The 6509 needs a Link
    // with read20/write20.
    if constexpr (requires(Link& l, std::uint32_t a, std::uint8_t v) {
                    l.read20(a);
                    l.write20(a, v);
                  }) {
      const std::uint8_t bank = access_bank_y_ ? bank_y_ : bank_i_;
      const auto physical = static_cast<std::uint32_t>(address) | (static_cast<std::uint32_t>(bank & 0x0F) << 16);
      if ((pins_ & M6502_RW) != 0) {
        std::uint8_t data = link_.read20(physical);
        if (address == 0x0000) {
          data = static_cast<std::uint8_t>(bank_i_ | 0xF0);  // the upper four bits read as 1 (MAME's m6509)
        } else if (address == 0x0001) {
          data = static_cast<std::uint8_t>(bank_y_ | 0xF0);
        }
        pins_ = (pins_ & ~0xFF0000ULL) | (static_cast<std::uint64_t>(data) << 16);
        return;
      }
      const auto value = static_cast<std::uint8_t>(pins_ >> 16);
      link_.write20(physical, value);
      if (address == 0x0000) {
        bank_i_ = static_cast<std::uint8_t>(value & 0x0F);
      } else if (address == 0x0001) {
        bank_y_ = static_cast<std::uint8_t>(value & 0x0F);
      }
    } else {
      static_cast<void>(address);
    }
  }

  std::uint64_t step_nmos(std::uint64_t pins) {
    if (!begin_cycle(pins)) {
      return pins;
    }
    M6502_RD();
    if (is_6509_) {
      const auto instruction = static_cast<std::uint16_t>(IR >> 3);
      const auto step = static_cast<std::uint8_t>(IR & 7);
      access_bank_y_ = (instruction == 0xB1 || instruction == 0x91) && (step == 3 || step == 4);
    }
    switch (IR++) {
#include "devices/cpu/m6502/m6502_nmos.inl"
    default: break;
    }
    end_cycle(pins);
    return pins;
  }

  // The instructions that WDC's part adds (Rockwell's has those for bits), a cycle at a time (their bus cycles as in Harte's wdc65c02 tests): RMB, SMB,
  // BBR and BBS, whose opcodes hold the bit's number in bits 4 to 6 and whether it is to be set in bit 7, WAI and STP.
  static constexpr std::uint16_t kWai = 0xCB;
  static constexpr std::uint16_t kStp = 0xDB;
  [[nodiscard]] bool wdc_only(std::uint16_t op) const {
    return (bit_instructions_ && (op & 7) == 7) || (waits_and_stops_ && (op == kWai || op == kStp));
  }
  void step_wdc(std::uint64_t& pins, std::uint16_t op) {
    const int step = IR & 7;
    ++IR;
    if (op == kWai || op == kStp) {
      // An interrupt ends WAI even with the I flag set, when it isn't taken; only a reset ends STP
      const bool woken = (pins & M6502_RES) != 0 || (op == kWai && ((pins & M6502_IRQ) != 0 || nmi_pip != 0));
      M6502_SA(PC);
      if (step == 1 && !woken) {
        --IR;
      } else if (step == 2) {
        M6502_FETCH();
      }
      return;
    }
    const auto mask = static_cast<std::uint8_t>(1 << ((op >> 4) & 7));
    const bool set = (op & 0x80) != 0;
    if (step == 0) {
      M6502_SA(PC++);
    } else if (step == 1) {
      M6502_SA(M6502_GD());
    } else if (step == 2) {
      // the zero page is read again
    } else if ((op & 8) == 0) {
      if (step == 3) {
        const std::uint8_t value = M6502_GD();
        M6502_SD(set ? value | mask : value & ~mask);
        M6502_WR();
      } else {
        M6502_FETCH();
      }
    } else if (step == 3) {
      AD = M6502_GD();
      M6502_SA(PC++);
    } else if (step == 4) {
      const bool taken = ((AD & mask) != 0) == set;
      AD = PC + static_cast<std::int8_t>(M6502_GD());
      M6502_SA(PC);
      if (!taken) {
        M6502_FETCH();
      }
    } else if (step == 5 && (AD & 0xFF00) == (PC & 0xFF00)) {
      PC = AD;
      irq_pip >>= 1;
      nmi_pip >>= 1;
      M6502_FETCH();
    } else if (step == 6) {
      PC = AD;
      M6502_FETCH();
    }
  }

  std::uint64_t step_cmos(std::uint64_t pins) {
    if (!begin_cycle(pins)) {
      return pins;
    }
    M6502_RD();
    if (wdc_only(static_cast<std::uint16_t>(IR >> 3))) {
      step_wdc(pins, static_cast<std::uint16_t>(IR >> 3));
      end_cycle(pins);
      return pins;
    }
    switch (IR++) {
#include "devices/cpu/m6502/m6502_cmos.inl"
    default: break;
    }
    end_cycle(pins);
    return pins;
  }

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#undef M6502_SA
#undef M6502_GA
#undef M6502_SAD
#undef M6502_FETCH
#undef M6502_SD
#undef M6502_GD
#undef M6502_ON
#undef M6502_OFF
#undef M6502_RD
#undef M6502_WR
#undef M6502_NZ

  Link& link_;
  bool cmos_;
  bool is_6509_ = false;
  bool bit_instructions_ = false;
  bool waits_and_stops_ = false;
  bool decimal_ = true;
  std::uint8_t bank_i_ = 0x0F, bank_y_ = 0x0F;
  bool access_bank_y_ = false;
  std::uint64_t pins_ = 0, last_pins_ = 0;
  std::uint16_t irq_pip = 0;
  std::uint32_t nmi_pip = 0;  // wider than floooh's: a latched edge is kept until it is taken
  std::uint8_t brk_flags = 0;
  bool no_poll_ = false;  // a one-cycle NOP just ran: no interrupt poll at the next instruction
  // the step of this instruction a RDY stall last held (0xFF: none), for the SH* stores
  std::uint8_t stall_step_ = 0xFF;
  std::uint8_t ane_magic_ = 0xEE;
  bool stall_credit_ = false, stalled_ = false;
  bool held_read_ = false;      // the hold is on a read other than an opcode fetch
  bool irq_credited_ = false;   // VICE's extra cycle given to this IRQ assertion
  bool credit_check_ = false;   // that credit was given last cycle: drop it if I is now set
  bool so_ = true;        // the SO pin's level (high: inactive)
  std::uint16_t instruction_pc_ = 0;
};

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amstradcpc/loader_accel.h"

#include "cores/amstradcpc/machine.h"

#include <algorithm>

namespace vitrine::cores::cpc {

namespace {

// The registers compared between passes, as indices into the Z80's Regs: the 8-bit registers a loop may
// count in first (in the order of `kRegIndex` below), then MEMPTR, then those that must not change.
constexpr std::array<int, 26> kRegs = {
    Cpu::A,   Cpu::B,   Cpu::C,   Cpu::D,   Cpu::E,   Cpu::H,   Cpu::L,      // 0-6: may count
    Cpu::B_s, Cpu::C_s, Cpu::D_s, Cpu::E_s, Cpu::H_s, Cpu::L_s,             // 7-12: may count (EXX)
    Cpu::W,   Cpu::Z,                                                       // 13-14: MEMPTR, a pair
    Cpu::F,   Cpu::Ixl, Cpu::Ixh, Cpu::Iyl, Cpu::Iyh, Cpu::SPl, Cpu::SPh, Cpu::I, Cpu::A_s, Cpu::F_s,
    Cpu::R};
constexpr int kCounters = 13;
constexpr int kW = 13, kZ = 14, kR = 25;

// The Z80's register field (B C D E H L (HL) A) as an index into kRegs; -1 for (HL).
constexpr std::array<int, 8> kRegIndex = {1, 2, 3, 4, 5, 6, -1, 0};

// One instruction, as far as the loop analysis needs it.
struct Insn {
  enum Op {
    Bad,      // anything else: the loop isn't accelerated
    Nop,
    Load,     // LD r,r'
    LoadImm,  // LD r,n
    IncDec,   // INC r / DEC r
    AddImm,   // ADD A,n
    Alu,      // AND / XOR / OR with r or n: A and F from A and the operand
    Rotate,   // RLCA RRCA RLA RRA CPL: A and the carry from A (RLA, RRA: and the carry); Z, S, P/V kept
    Bit,      // BIT b,r: F from r
    InImm,    // IN A,(n): the port A:n; F kept
    InC,      // IN r,(C): the port BC; F from the value
    Compare,  // CP r / CP n: F from A and the operand
    Exx,      // EXX: BC, DE and HL swapped with the shadow set
    KeepF,    // SCF, CCF: F's carry set or flipped (a counter's zero kept)
    Exit,     // a conditional jump or return out of the loop
    Back,     // the conditional jump back to the loop's start (DJNZ: counting in B)
  } op = Bad;
  int length = 1;
  int dst = -1;  // kRegs indices
  int src = -1;
  int step = 0;  // IncDec: +1 or -1; AddImm: n
  std::uint16_t target = 0;
  bool zero_or_carry = true;  // Exit/Back: tests Z or C (not S or P/V, which a counter crosses midway)
  bool carry = false;         // Exit: tests the carry (NC, C), else Z, S or P/V
  int code = 0;               // Rotate, KeepF: the opcode
  bool djnz = false;
};

Insn decode(const Machine& m, std::uint16_t pc) {
  const auto at = [&](int off) { return m.peek(static_cast<std::uint16_t>(pc + off)); };
  const int op = at(0);
  Insn d;
  const int y = (op >> 3) & 7, z = op & 7;
  if (op >= 0x40 && op <= 0x7F) {
    if (op != 0x76 && kRegIndex[y] >= 0 && kRegIndex[z] >= 0) {
      d.op = Insn::Load;
      d.dst = kRegIndex[y];
      d.src = kRegIndex[z];
    }
    return d;
  }
  if ((op & 0xC6) == 0x04 && kRegIndex[y] >= 0) {
    d.op = Insn::IncDec;
    d.dst = kRegIndex[y];
    d.step = (op & 1) != 0 ? -1 : 1;
    return d;
  }
  if ((op & 0xC7) == 0x06 && kRegIndex[y] >= 0) {
    d.op = Insn::LoadImm;
    d.dst = kRegIndex[y];
    d.length = 2;
    return d;
  }
  // AND / XOR / OR r, and CP r (not ADD, ADC, SUB or SBC)
  if (op >= 0xA0 && op <= 0xBF && kRegIndex[z] >= 0) {
    d.op = op >= 0xB8 ? Insn::Compare : Insn::Alu;
    d.src = kRegIndex[z];
    return d;
  }
  // a conditional jump or return on any condition: JP cc,nn (C2 + 8cc), RET cc (C0 + 8cc)
  if ((op & 0xC7) == 0xC2 || (op & 0xC7) == 0xC0) {
    d.zero_or_carry = y < 4;
    d.carry = y == 2 || y == 3;
    if ((op & 7) == 2) {
      d.length = 3;
      d.target = static_cast<std::uint16_t>(at(1) | at(2) << 8);
      d.op = d.target < pc ? Insn::Back : Insn::Exit;
    } else {
      d.op = Insn::Exit;
    }
    return d;
  }
  switch (op) {
    case 0x00:
      d.op = Insn::Nop;
      return d;
    case 0x07:
    case 0x0F:
    case 0x17:
    case 0x1F:
    case 0x2F:
      d.op = Insn::Rotate;
      d.code = op;
      return d;
    case 0xC6:
      d.op = Insn::AddImm;
      d.length = 2;
      d.step = at(1);
      return d;
    case 0xE6:
    case 0xEE:
    case 0xF6:
      d.op = Insn::Alu;
      d.length = 2;
      return d;
    case 0xFE:
      d.op = Insn::Compare;
      d.length = 2;
      return d;
    case 0x01:  // LD BC,nn / LD DE,nn / LD HL,nn: two constant loads
    case 0x11:
    case 0x21:
      d.op = Insn::LoadImm;
      d.dst = op == 0x01 ? 1 : op == 0x11 ? 3 : 5;
      d.src = d.dst + 1;  // (the pair's other half)
      d.length = 3;
      return d;
    case 0xD9:
      d.op = Insn::Exx;
      return d;
    case 0x37:
    case 0x3F:
      d.op = Insn::KeepF;
      d.code = op;
      return d;
    case 0x18:  // JR e, back: an unconditional loop
      d.length = 2;
      d.target = static_cast<std::uint16_t>(pc + 2 + static_cast<std::int8_t>(at(1)));
      d.op = d.target < pc ? Insn::Back : Insn::Bad;
      return d;
    case 0xC3:  // JP nn, back
      d.length = 3;
      d.target = static_cast<std::uint16_t>(at(1) | at(2) << 8);
      d.op = d.target < pc ? Insn::Back : Insn::Bad;
      return d;
    case 0x10:  // DJNZ: DEC B, and back while not zero
      d.length = 2;
      d.target = static_cast<std::uint16_t>(pc + 2 + static_cast<std::int8_t>(at(1)));
      d.op = d.target < pc ? Insn::Back : Insn::Bad;
      d.djnz = true;
      return d;
    case 0x20:
    case 0x28:
    case 0x30:
    case 0x38:
      d.carry = op >= 0x30;
      d.length = 2;
      d.target = static_cast<std::uint16_t>(pc + 2 + static_cast<std::int8_t>(at(1)));
      d.op = d.target < pc ? Insn::Back : Insn::Exit;
      return d;
    case 0xDB:
      d.op = Insn::InImm;
      d.length = 2;
      return d;
    case 0xED: {
      const int e = at(1);
      // IN r,(C), not IN F,(C)
      if ((e & 0xC7) == 0x40 && kRegIndex[(e >> 3) & 7] >= 0) {
        d.op = Insn::InC;
        d.dst = kRegIndex[(e >> 3) & 7];
        d.length = 2;
      }
      return d;
    }
    case 0xCB: {
      const int e = at(1);
      if ((e & 0xC0) == 0x40 && kRegIndex[e & 7] >= 0) {
        d.op = Insn::Bit;
        d.src = kRegIndex[e & 7];
        d.length = 2;
      }
      return d;
    }
    default:
      return d;
  }
}

} // namespace

thread_local std::map<std::uint16_t, LoaderAccel::LoopReport>* LoaderAccel::survey_ = nullptr;

void LoaderAccel::reset() {
  seen_read_ = false;
  observed_ = 0;
  have_delta_ = false;
  pass_ = 0;
  trusted_ = false;
}

std::array<std::uint8_t, 48> LoaderAccel::code_around(const Machine& m, std::uint16_t pc) const {
  std::array<std::uint8_t, 48> code{};
  for (int k = 0; k < 48; ++k) {
    code[static_cast<std::size_t>(k)] = m.peek(static_cast<std::uint16_t>(pc - 32 + k));
  }
  return code;
}

void LoaderAccel::on_port_read(std::uint16_t pc, std::int64_t cycle, bool level) {
  seen_read_ = true;
  read_pc_ = pc;
  read_cycle_ = cycle;
  read_level_ = level;
}

// The loop through the tape's IN (ending at pc_), followed from the jump back's target round to the jump
// back. What a skipped pass must not change is whether the loop ends: so every exit test's flags must be
// the same in every pass, or come from a counter the skip keeps short of wrapping. A register is
// "varying" if it steps between passes (the observation); a value or flag computed from a varying
// register varies too. The ports read in skipped passes read what they read now (the tape's level until
// the edge, the keyboard as it is held). Returns why not, or empty.
std::string LoaderAccel::analyse_loop(const Machine& m, const std::array<std::int16_t, kTracked>& delta) const {
  // find the jump back after the IN
  std::uint16_t p = pc_;
  std::uint16_t head = 0;
  bool found = false;
  for (int n = 0; n < 12; ++n) {
    const Insn d = decode(m, p);
    if (d.op == Insn::Back) {
      head = d.target;
      found = true;
      break;
    }
    if (d.op == Insn::Bad) {
      return "unknown instruction after the IN";
    }
    p = static_cast<std::uint16_t>(p + d.length);
  }
  if (!found) {
    return "no jump back after the IN";
  }
  if (static_cast<std::uint16_t>(pc_ - head) > 48) {
    return "loop too long";
  }

  // which registers step between passes (the observation, made just after the tape's IN: with an odd
  // number of EXX from the loop's start to the IN, the start sees the other set)
  std::array<bool, kCounters> varying{};
  for (int i = 0; i < kCounters; ++i) {
    varying[static_cast<std::size_t>(i)] = delta[static_cast<std::size_t>(i)] != 0;
  }
  const auto exx = [&] {
    for (int r = 1; r <= 6; ++r) {
      std::swap(varying[static_cast<std::size_t>(r)], varying[static_cast<std::size_t>(r + 6)]);
    }
  };
  {
    bool odd = false;
    for (std::uint16_t q = head; q != pc_;) {
      const Insn d = decode(m, q);
      if (d.op == Insn::Bad) {
        return "unknown instruction in the loop";
      }
      odd = odd != (d.op == Insn::Exx);
      q = static_cast<std::uint16_t>(q + d.length);
      if (static_cast<std::uint16_t>(q - head) > 48) {
        return "the tape's IN isn't in the loop";
      }
    }
    if (odd) {
      exx();
    }
  }
  // A varies only because it is loaded each pass; its value at the observation is the IN's
  varying[0] = false;
  // Z, S and P/V (`flags`) and the carry (`carry`) apart: rotates and SCF/CCF touch only the carry, INC and
  // DEC and BIT only the others
  enum class Flags { Constant, Counter, Varying };
  Flags flags = Flags::Constant, carry = Flags::Constant;
  int add_from = -1;  // LD A,r just before: the register an ADD A,n counts in
  bool saw_tape_in = false;
  p = head;
  for (int n = 0; n < 32; ++n) {
    const Insn d = decode(m, p);
    const auto var = [&](int r) { return r >= 0 && varying[static_cast<std::size_t>(r)]; };
    int loaded_a_from = -1;
    switch (d.op) {
      case Insn::Bad:
        return "unknown instruction in the loop";
      case Insn::Nop:
        break;
      case Insn::KeepF:
        if (d.code == 0x37) {
          carry = Flags::Constant;  // SCF; CCF flips it, varying or not as before
        }
        break;
      case Insn::Exx:
        exx();
        break;
      case Insn::Load:
        varying[static_cast<std::size_t>(d.dst)] = var(d.src);
        if (d.dst == 0) {
          loaded_a_from = d.src;
        }
        break;
      case Insn::LoadImm:
        varying[static_cast<std::size_t>(d.dst)] = false;
        if (d.src >= 0) {
          varying[static_cast<std::size_t>(d.src)] = false;
        }
        break;
      case Insn::IncDec:
        // a counter: its zero ends the loop only by wrapping or reaching 0, which the skip avoids
        flags = var(d.dst) ? Flags::Counter : Flags::Constant;
        break;
      case Insn::AddImm:
        if (var(0)) {
          // LD A,r : ADD A,n counting in r by n: its carry is r's wrap
          if (add_from < 0 || delta[static_cast<std::size_t>(add_from)] != static_cast<std::int8_t>(d.step)) {
            return "ADD on a varying value, not as a counter";
          }
          flags = carry = Flags::Counter;
        } else {
          flags = carry = Flags::Constant;
        }
        break;
      case Insn::Alu: {
        const bool v = var(0) || var(d.src);
        varying[0] = v;
        flags = v ? Flags::Varying : Flags::Constant;
        carry = Flags::Constant;  // AND, XOR and OR clear it
        break;
      }
      case Insn::Compare:
        flags = carry = var(0) || var(d.src) ? Flags::Varying : Flags::Constant;
        break;
      case Insn::Rotate: {
        if (d.code == 0x2F) {
          break;  // CPL: A complemented, the tested flags kept
        }
        // the carry is the bit rotated out of A; RLA and RRA take the old carry in, so from a varying carry A
        // varies
        const bool through_carry = d.code == 0x17 || d.code == 0x1F;
        const bool a_varied = var(0);
        varying[0] = a_varied || (through_carry && carry != Flags::Constant);
        carry = a_varied ? Flags::Varying : Flags::Constant;
        break;
      }
      case Insn::Bit:
        flags = var(d.src) ? Flags::Varying : Flags::Constant;
        break;
      case Insn::InImm:
        if (var(0)) {
          return "IN from a varying port";
        }
        varying[0] = false;
        if (static_cast<std::uint16_t>(p + d.length) == pc_) {
          saw_tape_in = true;
        }
        break;
      case Insn::InC:
        if (var(1)) {
          return "IN from a varying port";
        }
        varying[static_cast<std::size_t>(d.dst)] = false;
        flags = Flags::Constant;
        if (static_cast<std::uint16_t>(p + d.length) == pc_) {
          saw_tape_in = true;
        }
        break;
      case Insn::Exit: {
        const Flags tested = d.carry ? carry : flags;
        if (tested == Flags::Varying || (tested == Flags::Counter && !d.zero_or_carry)) {
          return "an exit tests a varying value";
        }
        break;
      }
      case Insn::Back:
        if (!saw_tape_in || d.target != head) {
          return "the jump back isn't to the loop's start through the tape's IN";
        }
        // DJNZ counts in B: its zero ends the loop, which the skip avoids as for any counter
        if (d.djnz && !var(1) && delta[1] == 0) {
          return "DJNZ on a B that doesn't count";
        }
        return {};
    }
    add_from = loaded_a_from;
    p = static_cast<std::uint16_t>(p + d.length);
  }
  return "loop too long";
}

void LoaderAccel::at_fetch(Machine& m) {
  seen_read_ = false;
  auto& cpu = m.cpu;
  const auto fetch_pc = cpu.reg16(Cpu::PCl, Cpu::PCh);
  Snapshot now{};
  for (int i = 0; i < kTracked; ++i) {
    now[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(cpu.Regs[kRegs[static_cast<std::size_t>(i)]]);
  }
  // back in a trusted loop: skip from this first pass, by what was measured before
  if (trusted_ && read_pc_ == trusted_pc_ && fetch_pc == trusted_fetch_pc_ && !cpu.IFF1() &&
      code_around(m, trusted_pc_) == trusted_code_) {
    pc_ = read_pc_;
    fetch_pc_ = fetch_pc;
    if (skip_to_edge(m, now, trusted_pass_, trusted_delta_, trusted_wz_step_)) {
      last_read_cycle_ = read_cycle_;
      last_level_ = read_level_;
      last_writes_ = m.bus_writes;
      return;
    }
  }
  const bool same_loop = observed_ > 0 && read_pc_ == pc_ && fetch_pc == fetch_pc_;
  if (!same_loop) {
    observed_ = 1;
    analysis_valid_ = false;
    have_delta_ = false;
    pc_ = read_pc_;
    fetch_pc_ = fetch_pc;
    last_ = now;
    last_read_cycle_ = read_cycle_;
    last_level_ = read_level_;
    last_writes_ = m.bus_writes;
    return;
  }
  // this pass, against the last
  const Snapshot prev = last_;
  const auto pass = read_cycle_ - last_read_cycle_;
  std::array<std::int16_t, kTracked> delta{};
  bool clean = read_level_ == last_level_ && m.bus_writes == last_writes_ && !cpu.IFF1() && pass > 0 && pass < 1024;
  for (int i = 0; i < kTracked && clean; ++i) {
    const auto s = static_cast<std::size_t>(i);
    if (i == kR) {
      delta[s] = static_cast<std::int16_t>((now[s] - prev[s]) & 0x7F);
    } else {
      delta[s] = static_cast<std::int16_t>(static_cast<std::int8_t>(static_cast<std::uint8_t>(now[s] - prev[s])));
      if (i >= kCounters && i != kW && i != kZ && delta[s] != 0) {
        clean = false;  // F, IX, IY, SP, I and the shadow set don't change in an edge loop
      }
    }
  }
  const bool steady = clean && have_delta_ && pass == pass_ && delta == delta_;
  ++observed_;
  have_delta_ = clean;
  pass_ = static_cast<int>(pass);
  delta_ = delta;
  last_ = now;
  last_read_cycle_ = read_cycle_;
  last_level_ = read_level_;
  last_writes_ = m.bus_writes;
  if (!steady) {
    return;
  }
  // the loop's analysis, once per loop found steady (and kept for the survey)
  if (analysed_pc_ != pc_ || !analysis_valid_) {
    analysed_pc_ = pc_;
    analysis_ = analyse_loop(m, delta);
    analysis_valid_ = true;
    if (survey_ != nullptr) {
      auto& r = (*survey_)[pc_];
      r.pc = pc_;
      r.verdict = analysis_.empty() ? "accelerated" : analysis_;
      r.pass_cycles = pass_;
      r.bytes.clear();
      for (int k = -32; k < 16; ++k) {
        r.bytes.push_back(m.peek(static_cast<std::uint16_t>(pc_ + k)));
      }
    }
  }
  if (survey_ != nullptr) {
    ++(*survey_)[pc_].steady_passes;
  }
  if (!analysis_.empty()) {
    return;
  }
  const auto wz_step = static_cast<std::uint16_t>((now[kW] << 8 | now[kZ]) - (prev[kW] << 8 | prev[kZ]));
  if (!trusted_ || trusted_pc_ != pc_ || trusted_fetch_pc_ != fetch_pc) {
    trusted_ = true;
    trusted_pc_ = pc_;
    trusted_fetch_pc_ = fetch_pc;
    trusted_pass_ = pass_;
    trusted_delta_ = delta;
    trusted_wz_step_ = wz_step;
    trusted_code_ = code_around(m, pc_);
  }
  skip_to_edge(m, now, pass, delta, wz_step);
}

bool LoaderAccel::skip_to_edge(Machine& m, const Snapshot& now, std::int64_t pass,
                               const std::array<std::int16_t, kTracked>& delta, std::uint16_t wz_step) {
  auto& cpu = m.cpu;
  // Where the edge is: the IN that sees it is the P-th from this one; the next is made that one by
  // skipping P - 1 passes of tape and registers.
  auto& deck = m.deck;
  const auto cycle = cpu.TotalExecutedCycles;
  const auto to_edge = deck.cycles_to_next_edge(cycle);
  if (to_edge <= 0 || deck.ear_level() != read_level_) {
    return false;  // no tape, or an edge has come since the IN: the loop sees it by itself
  }
  const auto from_read = (cycle - read_cycle_) + to_edge;
  const auto passes = (from_read + pass - 1) / pass;
  auto skip = passes - 1;
  // no skipped pass may end the loop: no counter wraps (carry) or reaches zero
  for (int i = 0; i < kCounters; ++i) {
    const auto s = static_cast<std::size_t>(i);
    const int d = delta[s];
    if (d > 0) {
      skip = std::min<std::int64_t>(skip, (255 - now[s]) / d);
    } else if (d < 0) {
      skip = std::min<std::int64_t>(skip, (now[s] - 1) / -d);
    }
  }
  if (skip <= 0) {
    return false;
  }
  for (int i = 0; i < kCounters; ++i) {
    const auto s = static_cast<std::size_t>(i);
    cpu.Regs[kRegs[s]] = static_cast<std::uint8_t>(now[s] + skip * delta[s]);
  }
  // MEMPTR (an IN's port + 1) steps as a 16-bit pair
  const auto wz_now = static_cast<std::uint16_t>(now[kW] << 8 | now[kZ]);
  const auto wz = static_cast<std::uint16_t>(wz_now + skip * wz_step);
  cpu.Regs[Cpu::W] = static_cast<std::uint8_t>(wz >> 8);
  cpu.Regs[Cpu::Z] = static_cast<std::uint8_t>(wz);
  cpu.Regs[Cpu::R] = static_cast<std::uint8_t>((now[kR] & 0x80) | ((now[kR] + skip * delta[kR]) & 0x7F));
  deck.advance(cycle, skip * pass);
  if (survey_ != nullptr) {
    auto& r = (*survey_)[pc_];
    ++r.skips;
    r.skipped_passes += skip;
  }
  // the next pass is not comparable with this one (its tape has moved on)
  have_delta_ = false;
  observed_ = 1;
  for (int i = 0; i < kTracked; ++i) {
    last_[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(cpu.Regs[kRegs[static_cast<std::size_t>(i)]]);
  }
  return true;
}

void LoaderAccel::sync_state(emu::StateArchive& ar) {
  ar.section("CpcLoaderAccel", 2, [&] {
    ar.sync("SeenRead", seen_read_);
    ar.sync("ReadPC", read_pc_);
    ar.sync("ReadCycle", read_cycle_);
    ar.sync("ReadLevel", read_level_);
    ar.sync("Observed", observed_);
    ar.sync("PC", pc_);
    ar.sync("FetchPC", fetch_pc_);
    ar.sync("LastReadCycle", last_read_cycle_);
    ar.sync("LastWrites", last_writes_);
    ar.sync_array("Last", std::span(last_));
    ar.sync("LastLevel", last_level_);
    ar.sync("Pass", pass_);
    ar.sync_array("Delta", std::span(delta_));
    ar.sync("HaveDelta", have_delta_);
    if (ar.section_version() >= 2) {
      ar.sync("Trusted", trusted_);
      ar.sync("TrustedPC", trusted_pc_);
      ar.sync("TrustedFetchPC", trusted_fetch_pc_);
      ar.sync("TrustedWZStep", trusted_wz_step_);
      ar.sync("TrustedPass", trusted_pass_);
      ar.sync_array("TrustedDelta", std::span(trusted_delta_));
      ar.sync_array("TrustedCode", std::span(trusted_code_));
    } else if (ar.is_reading()) {
      trusted_ = false;
    }
  });
  if (ar.is_reading()) {
    analysis_valid_ = false;  // (derived: worked out again)
  }
}

} // namespace vitrine::cores::cpc

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 6809's instructions decoded as devices/cpu/m6809 runs them (its page fall-through included), so what the
// debugger shows is what the CPU will do.

#include "devices/cpu/m6809/m6809_disassembler.h"

#include <array>
#include <cstdio>

namespace vitrine::devices {

namespace {

enum class Mode { Inh, Imm8, Imm16, Dir, Idx, Ext, Rel8, Rel16, PshS, PulS, PshU, PulU, Tfr, ImmStore };

struct Op {
  std::string name;
  Mode mode = Mode::Inh;
};

std::string hex2(unsigned v) {
  char b[8];
  std::snprintf(b, sizeof b, "$%02X", v & 0xFF);
  return b;
}
std::string hex4(unsigned v) {
  char b[8];
  std::snprintf(b, sizeof b, "$%04X", v & 0xFFFF);
  return b;
}

Op decode(unsigned page, unsigned o) {
  const unsigned hi = o >> 4, lo = o & 0xF;
  static const std::array<const char*, 16> kRmw = {"NEG", "NEG*", "NGC*", "COM", "LSR", "LSR*", "ROR", "ASR",
                                                    "LSL", "ROL",  "DEC",  "XDEC*", "INC", "TST", "XCLR*", "CLR"};
  if (hi == 0x0 || hi == 0x4 || hi == 0x5 || hi == 0x6 || hi == 0x7) {
    if (lo == 0xE && hi != 0x4 && hi != 0x5) {
      return {"JMP", hi == 0 ? Mode::Dir : hi == 6 ? Mode::Idx : Mode::Ext};
    }
    std::string n = kRmw[lo];
    if (hi == 0x4 || hi == 0x5) {
      const auto star = n.find('*');
      const char r = hi == 0x4 ? 'A' : 'B';
      if (star != std::string::npos) {
        n.insert(star, 1, r);
      } else {
        n.push_back(r);
      }
      return {n, Mode::Inh};
    }
    return {n, hi == 0 ? Mode::Dir : hi == 6 ? Mode::Idx : Mode::Ext};
  }
  switch (o) {
  case 0x12: return {"NOP", Mode::Inh};
  case 0x13: return {"SYNC", Mode::Inh};
  case 0x14:
  case 0x15:
  case 0xCD: return {"HCF*", Mode::Inh};
  case 0x16: return {"LBRA", Mode::Rel16};
  case 0x17: return {"LBSR", Mode::Rel16};
  case 0x18: return {"X18*", Mode::Inh};
  case 0x19: return {"DAA", Mode::Inh};
  case 0x1A: return {"ORCC", Mode::Imm8};
  case 0x1B: return {"NOP*", Mode::Inh};
  case 0x1C: return {"ANDCC", Mode::Imm8};
  case 0x1D: return {"SEX", Mode::Inh};
  case 0x1E: return {"EXG", Mode::Tfr};
  case 0x1F: return {"TFR", Mode::Tfr};
  default: break;
  }
  static const std::array<const char*, 16> kBranch = {"BRA", "BRN", "BHI", "BLS", "BCC", "BCS", "BNE", "BEQ",
                                                      "BVC", "BVS", "BPL", "BMI", "BGE", "BLT", "BGT", "BLE"};
  if (hi == 0x2) {
    if (page == 0) return {kBranch[lo], Mode::Rel8};
    if (page == 2) return {std::string("L") + kBranch[lo], Mode::Rel16};
    return {"ILLEGAL", Mode::Inh};
  }
  switch (o) {
  case 0x30: return page == 0 ? Op{"LEAX", Mode::Idx} : Op{"ILLEGAL", Mode::Inh};
  case 0x31: return page == 0 ? Op{"LEAY", Mode::Idx} : Op{"ILLEGAL", Mode::Inh};
  case 0x32: return page == 0 ? Op{"LEAS", Mode::Idx} : Op{"ILLEGAL", Mode::Inh};
  case 0x33: return page == 0 ? Op{"LEAU", Mode::Idx} : Op{"ILLEGAL", Mode::Inh};
  case 0x34: return {"PSHS", Mode::PshS};
  case 0x35: return {"PULS", Mode::PulS};
  case 0x36: return {"PSHU", Mode::PshU};
  case 0x37: return {"PULU", Mode::PulU};
  case 0x38: return {"ANDCC*", Mode::Imm8};
  case 0x39: return {"RTS", Mode::Inh};
  case 0x3A: return {"ABX", Mode::Inh};
  case 0x3B: return {"RTI", Mode::Inh};
  case 0x3C: return {"CWAI", Mode::Imm8};
  case 0x3D: return {"MUL", Mode::Inh};
  case 0x3E: return {page == 0 ? "RESET*" : page == 2 ? "SWI2*" : "FIRQ*", Mode::Inh};
  case 0x3F: return {page == 0 ? "SWI" : page == 2 ? "SWI2" : "SWI3", Mode::Inh};
  default: break;
  }
  if (hi < 0x8) {
    return {"ILLEGAL", Mode::Inh};
  }
  const unsigned m = hi & 3;
  const bool bside = (o & 0x40) != 0;
  const char r = bside ? 'B' : 'A';
  const Mode mode8 = m == 0 ? Mode::Imm8 : m == 1 ? Mode::Dir : m == 2 ? Mode::Idx : Mode::Ext;
  const Mode mode16 = m == 0 ? Mode::Imm16 : mode8;
  static const std::array<const char*, 12> kAlu = {"SUB", "CMP", "SBC", "", "AND", "BIT", "LD", "ST",
                                                   "EOR", "ADC", "OR",  "ADD"};
  if (lo <= 0xB && lo != 0x3 && lo != 0x7) return {std::string(kAlu[lo]) + r, mode8};
  if (lo == 0x7) {
    if (m == 0) return {std::string("ST") + r + "*", Mode::Imm8};
    return {std::string("ST") + r, mode8};
  }
  if (lo == 0x3) {
    if (page == 0) return {bside ? "ADDD" : "SUBD", mode16};
    if (page == 2) return {bside ? "XADDD*" : "CMPD", mode16};
    return {bside ? "XADDU*" : "CMPU", mode16};
  }
  if (lo == 0xC) {
    if (!bside) return {page == 0 ? "CMPX" : page == 2 ? "CMPY" : "CMPS", mode16};
    return page == 0 ? Op{"LDD", mode16} : Op{"ILLEGAL", Mode::Inh};
  }
  if (lo == 0xD) {
    if (!bside) {
      if (m == 0) return page == 0 ? Op{"BSR", Mode::Rel8} : Op{"LBRA", Mode::Rel16};
      return {"JSR", mode8};
    }
    return page == 0 ? Op{"STD", mode8} : Op{"ILLEGAL", Mode::Inh};
  }
  if (lo == 0xE) {
    if (page == 3) return {"ILLEGAL", Mode::Inh};
    if (!bside) return {page == 0 ? "LDX" : "LDY", mode16};
    return {page == 0 ? "LDU" : "LDS", mode16};
  }
  // lo == 0xF
  if (m == 0) return {bside ? "STU*" : "STX*", Mode::ImmStore};
  if (page == 3) return {"ILLEGAL", Mode::Inh};
  if (!bside) return {page == 0 ? "STX" : "STY", mode8};
  return {page == 0 ? "STU" : "STS", mode8};
}

const char* index_reg(unsigned post) {
  static const std::array<const char*, 4> kRegs = {"X", "Y", "U", "S"};
  return kRegs[(post >> 5) & 3];
}

std::string reg_list(unsigned post, bool s_stack) {
  static const std::array<const char*, 8> kNames = {"CC", "A", "B", "DP", "X", "Y", "?", "PC"};
  std::string out;
  for (int i = 0; i < 8; ++i) {
    if ((post & (1u << i)) == 0) continue;
    if (!out.empty()) out += ",";
    out += i == 6 ? (s_stack ? "U" : "S") : kNames[static_cast<std::size_t>(i)];
  }
  return out.empty() ? "#$00" : out;
}

const char* tfr_name(unsigned code) {
  static const std::array<const char*, 16> kNames = {"D", "X", "Y", "U", "S", "PC", "?6", "?7",
                                                     "A", "B", "CC", "DP", "?C", "?D", "?E", "?F"};
  return kNames[code & 0xF];
}

} // namespace

M6809Disassembly disassemble_m6809(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  std::uint16_t pc = address;
  auto next = [&] { return peek(pc++); };
  unsigned page = 0;
  unsigned o = next();
  // prefixes chain; the first decides the page
  int guard = 0;
  while ((o == 0x10 || o == 0x11) && guard++ < 8) {
    if (page == 0) page = o == 0x10 ? 2 : 3;
    o = next();
  }
  const Op op = decode(page, o);
  std::string text = op.name;
  auto u16 = [&] {
    const unsigned h = next();
    return (h << 8) | next();
  };
  switch (op.mode) {
  case Mode::Inh: break;
  case Mode::Imm8: text += " #" + hex2(next()); break;
  case Mode::Imm16: text += " #" + hex4(u16()); break;
  case Mode::ImmStore: {
    (void)next();
    text += " #" + hex2(peek(pc));
    ++pc;
    break;
  }
  case Mode::Dir: text += " <" + hex2(next()); break;
  case Mode::Ext: text += " " + hex4(u16()); break;
  case Mode::Rel8: {
    const auto rel = static_cast<std::int8_t>(next());
    text += " " + hex4(static_cast<unsigned>(pc + rel));
    break;
  }
  case Mode::Rel16: {
    const unsigned rel = u16();
    text += " " + hex4(pc + rel);
    break;
  }
  case Mode::PshS:
  case Mode::PulS: text += " " + reg_list(next(), true); break;
  case Mode::PshU:
  case Mode::PulU: text += " " + reg_list(next(), false); break;
  case Mode::Tfr: {
    const unsigned post = next();
    text += std::string(" ") + tfr_name(post >> 4) + "," + tfr_name(post & 0xF);
    break;
  }
  case Mode::Idx: {
    const unsigned post = next();
    const char* r = index_reg(post);
    std::string operand;
    if ((post & 0x80) == 0) {
      const int off = static_cast<int>(post & 0x0F) - static_cast<int>(post & 0x10);
      operand = std::to_string(off) + "," + r;
    } else {
      const bool indirect = (post & 0x10) != 0;
      switch (post & 0x0F) {
      case 0x0: operand = std::string(",") + r + "+"; break;
      case 0x1: operand = std::string(",") + r + "++"; break;
      case 0x2: operand = std::string(",-") + r; break;
      case 0x3: operand = std::string(",--") + r; break;
      case 0x4: operand = std::string(",") + r; break;
      case 0x5: operand = std::string("B,") + r; break;
      case 0x6: operand = std::string("A,") + r; break;
      case 0x7: operand = std::string("A,") + r + "*"; break;
      case 0x8: operand = std::to_string(static_cast<std::int8_t>(next())) + "," + r; break;
      case 0x9: operand = hex4(u16()) + "," + r; break;
      case 0xA: operand = "*,PC"; break;
      case 0xB: operand = std::string("D,") + r; break;
      case 0xC: operand = std::to_string(static_cast<std::int8_t>(next())) + ",PCR"; break;
      case 0xD: operand = hex4(u16()) + ",PCR"; break;
      case 0xE: operand = "*"; break;
      default: operand = hex4(u16()); break;
      }
      if (indirect) operand = "[" + operand + "]";
    }
    text += " " + operand;
    break;
  }
  }
  return {text, static_cast<int>(static_cast<std::uint16_t>(pc - address))};
}

} // namespace vitrine::devices

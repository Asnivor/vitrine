// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/m6800/6800dasm.cpp, 6800dasm.h (the 6803's opcode table and formats)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#include "devices/cpu/m6801/m6801_disassembler.h"

#include <array>
#include <cstdio>

namespace vitrine::devices {

namespace {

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

enum class Mode { Inherent, Relative, Imm8, Imm16, Direct, Indexed, Extended };

struct Op {
  const char* name;
  Mode mode;
  int length;
};

M6801Disassembly illegal() { return {"ILLEGAL", 1}; }

bool rmw_name(unsigned low, const char*& name, bool& has_op) {
  has_op = true;
  switch (low) {
  case 0x0: name = "NEG"; return true;
  case 0x3: name = "COM"; return true;
  case 0x4: name = "LSR"; return true;
  case 0x6: name = "ROR"; return true;
  case 0x7: name = "ASR"; return true;
  case 0x8: name = "ASL"; return true;
  case 0x9: name = "ROL"; return true;
  case 0xA: name = "DEC"; return true;
  case 0xC: name = "INC"; return true;
  case 0xD: name = "TST"; return true;
  case 0xF: name = "CLR"; return true;
  case 0xE: name = "JMP"; return true;
  default: has_op = false; return false;
  }
}

M6801Disassembly decode(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  const std::uint8_t op = peek(address);
  const auto byte = [&](unsigned offset) { return peek(static_cast<std::uint16_t>(address + offset)); };
  const auto branch = [&](const char* name) {
    const std::uint16_t target = static_cast<std::uint16_t>(
        address + 2 + static_cast<std::int16_t>(static_cast<std::int8_t>(byte(1))));
    return M6801Disassembly{std::string(name) + " " + hex4(target), 2};
  };
  const auto format = [&](const Op& o) -> M6801Disassembly {
    switch (o.mode) {
    case Mode::Inherent: return {o.name, 1};
    case Mode::Relative: return branch(o.name);
    case Mode::Imm8: return {std::string(o.name) + " #" + hex2(byte(1)), 2};
    case Mode::Imm16: return {std::string(o.name) + " #" + hex4((byte(1) << 8) | byte(2)), 3};
    case Mode::Direct: return {std::string(o.name) + " " + hex2(byte(1)), 2};
    case Mode::Indexed: return {std::string(o.name) + " " + hex2(byte(1)) + ",X", 2};
    case Mode::Extended: return {std::string(o.name) + " " + hex4((byte(1) << 8) | byte(2)), 3};
    }
    return illegal();
  };

  if (op >= 0x80) {
    const bool bside = op >= 0xC0;
    const unsigned mode = (op >> 4) & 0x03u;
    const unsigned low = op & 0x0F;
    const char* name = nullptr;
    bool is16 = false;
    if (!bside) {
      static constexpr std::array<const char*, 16> kA = {
          "SUBA", "CMPA", "SBCA", "SUBD", "ANDA", "BITA", "LDA", "STA",
          "EORA", "ADCA", "ORA",  "ADDA", "CPX",  "JSR",  "LDS", "STS"};
      name = kA[low];
      is16 = low == 0x3 || low == 0xC || low == 0xE || low == 0xF;
      if (low == 0xD) {
        if (mode == 0) {
          return branch("BSR");
        }
        name = "JSR";
        is16 = false;
      }
    } else {
      static constexpr std::array<const char*, 16> kB = {
          "SUBB", "CMPB", "SBCB", "ADDD", "ANDB", "BITB", "LDB", "STB",
          "EORB", "ADCB", "ORB",  "ADDB", "LDD",  "STD",  "LDX", "STX"};
      name = kB[low];
      is16 = low == 0x3 || low == 0xC || low == 0xD || low == 0xE || low == 0xF;
    }
    Mode m;
    switch (mode) {
    case 0: m = is16 ? Mode::Imm16 : Mode::Imm8; break;
    case 1: m = Mode::Direct; break;
    case 2: m = Mode::Indexed; break;
    default: m = Mode::Extended; break;
    }
    return format({name, m, 0});
  }

  if (op >= 0x60) {
    const unsigned low = op & 0x0F;
    const char* name = nullptr;
    bool has_op = false;
    if (!rmw_name(low, name, has_op)) {
      return illegal();
    }
    return format({name, op < 0x70 ? Mode::Indexed : Mode::Extended, 0});
  }

  if (op >= 0x40) {
    const unsigned low = op & 0x0F;
    const char* name = nullptr;
    bool has_op = false;
    if (!rmw_name(low, name, has_op) || low == 0xE) {
      return illegal();
    }
    static constexpr std::array<const char*, 16> kAccA = {
        "NEGA", "", "", "COMA", "LSRA", "", "RORA", "ASRA",
        "ASLA", "ROLA", "DECA", "", "INCA", "TSTA", "", "CLRA"};
    static constexpr std::array<const char*, 16> kAccB = {
        "NEGB", "", "", "COMB", "LSRB", "", "RORB", "ASRB",
        "ASLB", "ROLB", "DECB", "", "INCB", "TSTB", "", "CLRB"};
    return {(op < 0x50 ? kAccA : kAccB)[low], 1};
  }

  if (op >= 0x20 && op <= 0x2F) {
    static constexpr std::array<const char*, 16> kBranch = {
        "BRA", "BRN", "BHI", "BLS", "BCC", "BCS", "BNE", "BEQ",
        "BVC", "BVS", "BPL", "BMI", "BGE", "BLT", "BGT", "BLE"};
    return branch(kBranch[op & 0x0F]);
  }

  switch (op) {
  case 0x01: return {"NOP", 1};
  case 0x04: return {"LSRD", 1};
  case 0x05: return {"ASLD", 1};
  case 0x06: return {"TAP", 1};
  case 0x07: return {"TPA", 1};
  case 0x08: return {"INX", 1};
  case 0x09: return {"DEX", 1};
  case 0x0A: return {"CLV", 1};
  case 0x0B: return {"SEV", 1};
  case 0x0C: return {"CLC", 1};
  case 0x0D: return {"SEC", 1};
  case 0x0E: return {"CLI", 1};
  case 0x0F: return {"SEI", 1};
  case 0x10: return {"SBA", 1};
  case 0x11: return {"CBA", 1};
  case 0x16: return {"TAB", 1};
  case 0x17: return {"TBA", 1};
  case 0x19: return {"DAA", 1};
  case 0x1B: return {"ABA", 1};
  case 0x30: return {"TSX", 1};
  case 0x31: return {"INS", 1};
  case 0x32: return {"PULA", 1};
  case 0x33: return {"PULB", 1};
  case 0x34: return {"DES", 1};
  case 0x35: return {"TXS", 1};
  case 0x36: return {"PSHA", 1};
  case 0x37: return {"PSHB", 1};
  case 0x38: return {"PULX", 1};
  case 0x39: return {"RTS", 1};
  case 0x3A: return {"ABX", 1};
  case 0x3B: return {"RTI", 1};
  case 0x3C: return {"PSHX", 1};
  case 0x3D: return {"MUL", 1};
  case 0x3E: return {"WAI", 1};
  case 0x3F: return {"SWI", 1};
  default: return illegal();
  }
}

} // namespace

M6801Disassembly disassemble_m6801(std::uint16_t address,
                                   const std::function<std::uint8_t(std::uint16_t)>& peek) {
  return decode(address, peek);
}

M6801Disassembly disassemble_hd6301(std::uint16_t address,
                                    const std::function<std::uint8_t(std::uint16_t)>& peek) {
  const std::uint8_t op = peek(address);
  if (op == 0x18) {
    return {"XGDX", 1};
  }
  if (op == 0x1A) {
    return {"SLP", 1};
  }
  const char* name = nullptr;
  switch (op & 0xEF) {
  case 0x61: name = "AIM"; break;
  case 0x62: name = "OIM"; break;
  case 0x65: name = "EIM"; break;
  case 0x6B: name = "TIM"; break;
  default: return decode(address, peek);
  }
  const std::string mask = std::string(name) + " #" + hex2(peek(static_cast<std::uint16_t>(address + 1)));
  const std::string operand = hex2(peek(static_cast<std::uint16_t>(address + 2)));
  return {mask + "," + operand + (op < 0x70 ? ",X" : ""), 3};
}

} // namespace vitrine::devices

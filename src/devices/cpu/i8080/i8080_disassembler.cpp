// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/i8080/i8080_disassembler.h"

#include <cstdio>

namespace vitrine::devices {
namespace {

constexpr const char* kRegisters[8] = {"B", "C", "D", "E", "H", "L", "M", "A"};
constexpr const char* kPairs[4] = {"B", "D", "H", "SP"};
constexpr const char* kPushPairs[4] = {"B", "D", "H", "PSW"};
constexpr const char* kConditions[8] = {"NZ", "Z", "NC", "C", "PO", "PE", "P", "M"};
constexpr const char* kAlu[8] = {"ADD", "ADC", "SUB", "SBB", "ANA", "XRA", "ORA", "CMP"};
constexpr const char* kAluImmediate[8] = {"ADI", "ACI", "SUI", "SBI", "ANI", "XRI", "ORI", "CPI"};
constexpr const char* kRotates[4] = {"RLC", "RRC", "RAL", "RAR"};

std::string hex(unsigned value, int digits) {
  char buffer[16];
  std::snprintf(buffer, sizeof buffer, "%0*X", digits, value);
  return buffer;
}

std::string register_name(int index) { return kRegisters[index & 7]; }

} // namespace

I8080Disassembly disassemble_i8080(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read) {
  const auto at = [&](int offset) { return read(static_cast<std::uint16_t>(address + offset)); };
  const auto immediate = [&] { return static_cast<unsigned>(at(1)); };
  const auto word = [&] { return static_cast<unsigned>(at(1)) | (static_cast<unsigned>(at(2)) << 8); };
  const auto byte_text = [](unsigned value) { return hex(value, 2) + "h"; };
  const auto word_text = [](unsigned value) { return hex(value, 4) + "h"; };

  const std::uint8_t opcode = at(0);
  std::string text;
  int length = 1;

  if ((opcode & 0xC0) == 0x40) {
    if (opcode == 0x76) {
      text = "HLT";
    } else {
      text = "MOV " + register_name((opcode >> 3) & 7) + ", " + register_name(opcode & 7);
    }
  } else if ((opcode & 0xC0) == 0x80) {
    text = std::string(kAlu[(opcode >> 3) & 7]) + " " + register_name(opcode & 7);
  } else if ((opcode & 0xC7) == 0x04) {
    text = "INR " + register_name((opcode >> 3) & 7);
  } else if ((opcode & 0xC7) == 0x05) {
    text = "DCR " + register_name((opcode >> 3) & 7);
  } else if ((opcode & 0xC7) == 0x06) {
    text = "MVI " + register_name((opcode >> 3) & 7) + ", " + byte_text(immediate());
    length = 2;
  } else if ((opcode & 0xC7) == 0xC0) {
    text = std::string("R") + kConditions[(opcode >> 3) & 7];
  } else if ((opcode & 0xC7) == 0xC2) {
    text = std::string("J") + kConditions[(opcode >> 3) & 7] + " " + word_text(word());
    length = 3;
  } else if ((opcode & 0xC7) == 0xC4) {
    text = std::string("C") + kConditions[(opcode >> 3) & 7] + " " + word_text(word());
    length = 3;
  } else if ((opcode & 0xC7) == 0xC6) {
    text = std::string(kAluImmediate[(opcode >> 3) & 7]) + " " + byte_text(immediate());
    length = 2;
  } else if ((opcode & 0xC7) == 0xC7) {
    text = "RST " + std::to_string((opcode >> 3) & 7);
  } else if ((opcode & 0xCF) == 0xC1) {
    text = std::string("POP ") + kPushPairs[(opcode >> 4) & 3];
  } else if ((opcode & 0xCF) == 0xC5) {
    text = std::string("PUSH ") + kPushPairs[(opcode >> 4) & 3];
  } else if ((opcode & 0xCF) == 0xCD) {
    text = "CALL " + word_text(word());
    length = 3;
  } else if ((opcode & 0xCF) == 0x01) {
    text = std::string("LXI ") + kPairs[(opcode >> 4) & 3] + ", " + word_text(word());
    length = 3;
  } else if ((opcode & 0xCF) == 0x03) {
    text = std::string("INX ") + kPairs[(opcode >> 4) & 3];
  } else if ((opcode & 0xCF) == 0x0B) {
    text = std::string("DCX ") + kPairs[(opcode >> 4) & 3];
  } else if ((opcode & 0xCF) == 0x09) {
    text = std::string("DAD ") + kPairs[(opcode >> 4) & 3];
  } else {
    switch (opcode) {
    case 0x00:
    case 0x08:
    case 0x10:
    case 0x18:
    case 0x20:
    case 0x28:
    case 0x30:
    case 0x38: text = "NOP"; break;
    case 0x02: text = "STAX B"; break;
    case 0x12: text = "STAX D"; break;
    case 0x22:
      text = "SHLD " + word_text(word());
      length = 3;
      break;
    case 0x32:
      text = "STA " + word_text(word());
      length = 3;
      break;
    case 0x0A: text = "LDAX B"; break;
    case 0x1A: text = "LDAX D"; break;
    case 0x2A:
      text = "LHLD " + word_text(word());
      length = 3;
      break;
    case 0x3A:
      text = "LDA " + word_text(word());
      length = 3;
      break;
    case 0x07: text = kRotates[0]; break;
    case 0x0F: text = kRotates[1]; break;
    case 0x17: text = kRotates[2]; break;
    case 0x1F: text = kRotates[3]; break;
    case 0x27: text = "DAA"; break;
    case 0x2F: text = "CMA"; break;
    case 0x37: text = "STC"; break;
    case 0x3F: text = "CMC"; break;
    case 0xC3: text = "JMP " + word_text(word()); length = 3; break;
    case 0xCB: text = "JMP " + word_text(word()); length = 3; break; // undocumented alias
    case 0xC9: text = "RET"; break;
    case 0xD9: text = "RET"; break; // undocumented alias
    case 0xD3:
      text = "OUT " + byte_text(immediate());
      length = 2;
      break;
    case 0xDB:
      text = "IN " + byte_text(immediate());
      length = 2;
      break;
    case 0xE3: text = "XTHL"; break;
    case 0xE9: text = "PCHL"; break;
    case 0xEB: text = "XCHG"; break;
    case 0xF3: text = "DI"; break;
    case 0xFB: text = "EI"; break;
    case 0xF9: text = "SPHL"; break;
    default: text = "NOP"; break;
    }
  }
  return {text, length};
}

I8080Disassembly disassemble_i8085(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read) {
  const auto next = [&](int offset) {
    return static_cast<unsigned>(read(static_cast<std::uint16_t>(address + offset)));
  };
  const auto byte_operand = [&] { return " " + hex(next(1), 2) + "h"; };
  const auto word_operand = [&] { return " " + hex(next(1) | (next(2) << 8), 4) + "h"; };
  switch (read(address)) {
  case 0x08: return {"DSUB", 1};
  case 0x10: return {"ARHL", 1};
  case 0x18: return {"RDEL", 1};
  case 0x20: return {"RIM", 1};
  case 0x28: return {"LDHI" + byte_operand(), 2};
  case 0x30: return {"SIM", 1};
  case 0x38: return {"LDSI" + byte_operand(), 2};
  case 0xCB: return {"RSTV", 1};
  case 0xD9: return {"SHLX", 1};
  case 0xDD: return {"JNK" + word_operand(), 3};
  case 0xED: return {"LHLX", 1};
  case 0xFD: return {"JK" + word_operand(), 3};
  default: return disassemble_i8080(address, read);
  }
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/upd7801/upd7801_disassembler.h"

#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::array<std::string_view, 8> kRegisters = {"V", "A", "B", "C", "D", "E", "H", "L"};
constexpr std::array<std::string_view, 4> kPairs = {"SP", "B", "D", "H"};
constexpr std::array<std::string_view, 8> kAddresses = {"", "B", "D", "H", "D+", "H+", "D-", "H-"};
constexpr std::array<std::string_view, 10> kSpecials = {"PA", "PB", "PC", "MK", "MB", "MC", "TM0", "TM1", "S", "TMM"};
constexpr std::array<std::string_view, 5> kInterrupts = {"F0", "FT", "F1", "F2", "FS"};
// The operations as in an opcode's bits 3 to 6: with a byte and with a register.
constexpr std::array<std::string_view, 16> kImmediate = {"",    "ANI", "XRI", "ORI",  "ADINC", "GTI", "SUINB", "LTI",
                                                         "ADI", "ONI", "ACI", "OFFI", "SUI",   "NEI", "SBI",   "EQI"};
constexpr std::array<std::string_view, 16> kByRegister = {"",    "ANA", "XRA", "ORA",  "ADDNC", "GTA", "SUBNB", "LTA",
                                                          "ADD", "ONA", "ADC", "OFFA", "SUB",   "NEA", "SBB",   "EQA"};

struct Name {
  std::uint8_t opcode;
  std::string_view text;
};
constexpr Name kPlain[] = {{0x00, "NOP"}, {0x01, "HLT"},  {0x08, "RET"},  {0x09, "SIO"},   {0x10, "EX"},
                           {0x11, "EXX"}, {0x18, "RETS"}, {0x19, "STM"},  {0x21, "TABLE"}, {0x31, "BLOCK"},
                           {0x61, "DAA"}, {0x62, "RETI"}, {0x63, "CALB"}, {0x72, "SOFTI"}, {0x73, "JB"}};
constexpr Name kPlain48[] = {{0x0A, "SKC"},    {0x0C, "SKZ"},    {0x1A, "SKNC"},   {0x1C, "SKNZ"},   {0x20, "EI"},
                             {0x24, "DI"},     {0x2A, "CLC"},    {0x2B, "STC"},    {0x2C, "PEN"},    {0x2D, "PEX"},
                             {0x30, "RLL  A"}, {0x31, "RLR  A"}, {0x32, "RLL  C"}, {0x33, "RLR  C"}, {0x34, "SLL  A"},
                             {0x35, "SLR  A"}, {0x36, "SLL  C"}, {0x37, "SLR  C"}, {0x38, "RLD"},    {0x39, "RRD"},
                             {0x3C, "PER"}};
constexpr Name kWords[] = {{0x0E, "SSPD"}, {0x0F, "LSPD"}, {0x1E, "SBCD"}, {0x1F, "LBCD"},
                           {0x2E, "SDED"}, {0x2F, "LDED"}, {0x3E, "SHLD"}, {0x3F, "LHLD"}};

template <std::size_t kCount>
constexpr std::string_view find(const Name (&names)[kCount], int opcode) {
  for (const Name& name : names) {
    if (name.opcode == opcode) {
      return name.text;
    }
  }
  return {};
}

std::string hex(int value, int digits) {
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string out(static_cast<std::size_t>(digits), '0');
  for (int index = digits - 1; index >= 0; --index) {
    out[static_cast<std::size_t>(index)] = kDigits[static_cast<std::size_t>(value & 0xF)];
    value >>= 4;
  }
  return out;
}

std::string line(std::string_view mnemonic, const std::string& operands) {
  constexpr std::size_t kWidth = 5;
  std::string out(mnemonic);
  if (out.size() < kWidth) {
    out.resize(kWidth, ' ');
  } else {
    out += ' ';
  }
  return out + operands;
}

class Reader {
public:
  Reader(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek)
      : address_(address), peek_(peek) {}

  [[nodiscard]] Upd7801Disassembly instruction() const {
    const int opcode = byte(0);
    switch (opcode) {
    case 0x48:
      return after_48(byte(1));
    case 0x4C:
    case 0x4D:
      return in_or_out(opcode == 0x4C, byte(1));
    case 0x60:
      return by_register(byte(1));
    case 0x64:
      return by_constant(byte(1));
    case 0x70:
      return by_memory(byte(1));
    case 0x74: {
      const std::string_view name = kByRegister[static_cast<std::size_t>(byte(1) >> 3 & 0x0F)];
      return byte(1) >= 0x80 && (byte(1) & 7) == 0 && !name.empty()
                 ? Upd7801Disassembly{line(std::string(name) + "W", hex(byte(2), 2)), 3}
                 : illegal(3);
    }
    default:
      return opcode >= 0x78 ? jump(opcode) : simple(opcode);
    }
  }

private:
  static std::string text(std::string_view view) { return std::string(view); }
  static Upd7801Disassembly illegal(int length) { return {"ILLEGAL", length}; }
  static std::string named(int code) { return text(kRegisters[static_cast<std::size_t>(code & 7)]); }

  [[nodiscard]] int byte(int offset) const { return peek_(static_cast<std::uint16_t>(address_ + offset)); }
  [[nodiscard]] std::string word(int offset) const { return hex(byte(offset) | byte(offset + 1) << 8, 4); }

  [[nodiscard]] Upd7801Disassembly jump(int opcode) const {
    if (opcode >= 0xC0) {
      return {line("JR", hex((address_ + 1 + (opcode & 0x1F) - (opcode & 0x20)) & 0xFFFF, 4)), 1};
    }
    return opcode >= 0x80 ? Upd7801Disassembly{line("CALT", hex(0x80 + 2 * (opcode & 0x3F), 4)), 1}
                          : Upd7801Disassembly{line("CALF", hex(0x800 | (opcode & 7) << 8 | byte(1), 4)), 2};
  }

  [[nodiscard]] Upd7801Disassembly simple(int opcode) const {
    if (const std::string_view plain = find(kPlain, opcode); !plain.empty()) {
      return {text(plain), 1};
    }
    const int row = opcode >> 4;
    const int column = opcode & 0x0F;
    const auto operation = static_cast<std::size_t>(2 * row + (column & 1));
    if (opcode >= 0x68 && opcode < 0x70) {
      return {line("MVI", named(opcode) + "," + hex(byte(1), 2)), 2};
    }
    if (opcode >= 0x58 && opcode < 0x60) {
      return {line("BIT", std::to_string(opcode & 7) + "," + hex(byte(1), 2)), 2};
    }
    if (column == 5) {
      return {line(text(kImmediate[operation]) + "W", hex(byte(1), 2) + "," + hex(byte(2), 2)), 3};
    }
    if ((column == 6 && row > 0) || column == 7) {
      return {line(kImmediate[operation], "A," + hex(byte(1), 2)), 2};
    }
    if (row < 4) {
      const std::string pair = text(kPairs[static_cast<std::size_t>(row)]);
      switch (column) {
      case 2:
        return {line("INX", pair), 1};
      case 3:
        return {line("DCX", pair), 1};
      case 4:
        return {line("LXI", pair + "," + word(1)), 3};
      default:
        break;
      }
    }
    if (column >= 0x0A && row < 2) {
      return {line("MOV", row == 0 ? "A," + named(opcode) : named(opcode) + ",A"), 1};
    }
    if (column >= 9 && (row == 2 || row == 3)) {
      return {line(row == 2 ? "LDAX" : "STAX", text(kAddresses[static_cast<std::size_t>(opcode & 7)])), 1};
    }
    switch (opcode) {
    case 0x20:
      return {line("INRW", hex(byte(1), 2)), 2};
    case 0x30:
      return {line("DCRW", hex(byte(1), 2)), 2};
    case 0x28:
      return {line("LDAW", hex(byte(1), 2)), 2};
    case 0x38:
      return {line("STAW", hex(byte(1), 2)), 2};
    case 0x41:
    case 0x42:
    case 0x43:
      return {line("INR", named(opcode)), 1};
    case 0x51:
    case 0x52:
    case 0x53:
      return {line("DCR", named(opcode)), 1};
    case 0x44:
      return {line("CALL", word(1)), 3};
    case 0x54:
      return {line("JMP", word(1)), 3};
    case 0x49:
    case 0x4A:
    case 0x4B:
      return {line("MVIX", text(kPairs[static_cast<std::size_t>(opcode & 3)]) + "," + hex(byte(1), 2)), 2};
    case 0x4E:
    case 0x4F:
      return {line("JRE", hex((address_ + 2 + byte(1) - ((opcode & 1) != 0 ? 0x100 : 0)) & 0xFFFF, 4)), 2};
    case 0x71:
      return {line("MVIW", hex(byte(1), 2) + "," + hex(byte(2), 2)), 3};
    default:
      return illegal(1);
    }
  }

  static Upd7801Disassembly after_48(int code) {
    const int row = code >> 4;
    const int column = code & 0x0F;
    if (row < 4 && column >= 0x0E) {
      const std::string pair = row == 0 ? "VA" : text(kPairs[static_cast<std::size_t>(row)]);
      return {line(column == 0x0E ? "PUSH" : "POP", pair), 2};
    }
    if (row < 2 && column < 5) {
      return {line(row == 0 ? "SKIT" : "SKNIT", text(kInterrupts[static_cast<std::size_t>(column)])), 2};
    }
    const std::string_view plain = find(kPlain48, code);
    return plain.empty() ? illegal(2) : Upd7801Disassembly{text(plain), 2};
  }

  static Upd7801Disassembly in_or_out(bool in, int code) {
    const auto index = static_cast<std::size_t>(code & 0x3F);
    if (code >= 0xC0) {
      if (index >= kSpecials.size()) {
        return illegal(2);
      }
      const std::string special = text(kSpecials[index]);
      return {line("MOV", in ? "A," + special : special + ",A"), 2};
    }
    return {line(in ? "IN" : "OUT", hex(code, 2)), 2};
  }

  static Upd7801Disassembly by_register(int code) {
    const std::string_view name = kByRegister[static_cast<std::size_t>(code >> 3 & 0x0F)];
    if (name.empty()) {
      return illegal(2);
    }
    return {line(name, code >= 0x80 ? "A," + named(code) : named(code) + ",A"), 2};
  }

  [[nodiscard]] Upd7801Disassembly by_constant(int code) const {
    const std::string_view name = kImmediate[static_cast<std::size_t>(code >> 3 & 0x0F)];
    if (name.empty() || (code >= 0x80 && (code & 7) > 3)) {
      return illegal(3);
    }
    const std::string to = code >= 0x80 ? text(kSpecials[static_cast<std::size_t>(code & 7)]) : named(code);
    return {line(name, to + "," + hex(byte(2), 2)), 3};
  }

  [[nodiscard]] Upd7801Disassembly by_memory(int code) const {
    if (code >= 0x80) {
      const std::string_view name = kByRegister[static_cast<std::size_t>(code >> 3 & 0x0F)];
      const std::string_view at = kAddresses[static_cast<std::size_t>(code & 7)];
      return name.empty() || at.empty() ? illegal(2) : Upd7801Disassembly{line(text(name) + "X", text(at)), 2};
    }
    if (code >= 0x68 && (code < 0x70 || code >= 0x78)) {
      const std::string at = word(2);
      return {line("MOV", code < 0x70 ? named(code) + "," + at : at + "," + named(code)), 4};
    }
    const std::string_view name = find(kWords, code);
    return name.empty() ? illegal(4) : Upd7801Disassembly{line(name, word(2)), 4};
  }

  std::uint16_t address_;
  const std::function<std::uint8_t(std::uint16_t)>& peek_;
};

} // namespace

Upd7801Disassembly disassemble_upd7801(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  return Reader(address, peek).instruction();
}

} // namespace vitrine::devices

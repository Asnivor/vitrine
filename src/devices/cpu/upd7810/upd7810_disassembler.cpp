// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/upd7810/upd7810_disassembler.h"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace vitrine::devices {
namespace {

using Line = Upd7801Disassembly;

constexpr std::array<std::string_view, 8> kRegisters = {"V", "A", "B", "C", "D", "E", "H", "L"};
constexpr std::array<std::string_view, 4> kPairs = {"SP", "B", "D", "H"};
constexpr std::array<std::string_view, 5> kPushed = {"V", "B", "D", "H", "EA"};
constexpr std::array<std::string_view, 8> kAddresses = {"", "B", "D", "H", "D+", "H+", "D-", "H-"};
constexpr std::array<std::string_view, 8> kIndexed = {"", "", "", "D+", "H+A", "H+B", "H+EA", "H+"};
constexpr std::array<std::string_view, 0x29> kSpecials = {
    "PA", "PB", "PC", "PD",  "",    "PF",  "MKH", "MKL", "ANM", "SMH", "SML", "EOM", "ETMM", "TMM",
    "",   "",   "MM", "MCC", "MA",  "MB",  "MC",  "",    "",    "MF",  "TXB", "RXB", "TM0",  "TM1",
    "",   "",   "",   "",    "CR0", "CR1", "CR2", "CR3", "",    "",    "",    "",    "ZCM"};
constexpr std::array<std::string_view, 21> kEvents = {"NMI",  "FT0", "FT1", "F1",  "F2",  "FE0", "FE1",
                                                      "FEIN", "FAD", "FSR", "FST", "ER",  "OV",  "",
                                                      "",     "",    "AN4", "AN5", "AN6", "AN7", "SB"};
// The operations as in an opcode's bits 3 to 6: with a byte, with a register and with EA.
constexpr std::array<std::string_view, 16> kImmediate = {"MVI", "ANI", "XRI", "ORI",  "ADINC", "GTI", "SUINB", "LTI",
                                                         "ADI", "ONI", "ACI", "OFFI", "SUI",   "NEI", "SBI",   "EQI"};
constexpr std::array<std::string_view, 16> kByRegister = {"",    "ANA", "XRA", "ORA",  "ADDNC", "GTA", "SUBNB", "LTA",
                                                          "ADD", "ONA", "ADC", "OFFA", "SUB",   "NEA", "SBB",   "EQA"};
constexpr std::array<std::string_view, 16> kWide = {"",     "DAN", "DXR",  "DOR",  "DADDNC", "DGT", "DSUBNB", "DLT",
                                                    "DADD", "DON", "DADC", "DOFF", "DSUB",   "DNE", "DSBB",   "DEQ"};

struct Name {
  std::uint8_t opcode;
  std::string_view text;
};
constexpr Name kPlain[] = {{0x00, "NOP"},   {0x08, "MOV  A,EAH"}, {0x09, "MOV  A,EAL"}, {0x10, "EXA"},
                           {0x11, "EXX"},   {0x18, "MOV  EAH,A"}, {0x19, "MOV  EAL,A"}, {0x21, "JB"},
                           {0x31, "BLOCK"}, {0x50, "EXH"},        {0x61, "DAA"},        {0x62, "RETI"},
                           {0x72, "SOFTI"}, {0xA8, "INX  EA"},    {0xA9, "DCX  EA"},    {0xAA, "EI"},
                           {0xB8, "RET"},   {0xB9, "RETS"},       {0xBA, "DI"}};
constexpr Name kPlain48[] = {
    {0x0A, "SK   CY"}, {0x0B, "SK   HC"},      {0x0C, "SK   Z"},       {0x1A, "SKN  CY"},      {0x1B, "SKN  HC"},
    {0x1C, "SKN  Z"},  {0x28, "JEA"},          {0x29, "CALB"},         {0x2A, "CLC"},          {0x2B, "STC"},
    {0x2D, "MUL  A"},  {0x2E, "MUL  B"},       {0x2F, "MUL  C"},       {0x38, "RLD"},          {0x39, "RRD"},
    {0x3A, "NEGA"},    {0x3B, "HLT"},          {0x3D, "DIV  A"},       {0x3E, "DIV  B"},       {0x3F, "DIV  C"},
    {0xA0, "DSLR EA"}, {0xA4, "DSLL EA"},      {0xA8, "TABLE"},        {0xB0, "DRLR EA"},      {0xB4, "DRLL EA"},
    {0xBB, "STOP"},    {0xC0, "DMOV EA,ECNT"}, {0xC1, "DMOV EA,ECPT"}, {0xD2, "DMOV ETM0,EA"}, {0xD3, "DMOV ETM1,EA"}};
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

  [[nodiscard]] Line instruction() const {
    const int opcode = byte(0);
    switch (opcode) {
    case 0x48:
      return after_48(byte(1));
    case 0x4C:
    case 0x4D: {
      const std::string special = byte(1) >= 0xC0 ? special_name(byte(1) & 0x3F) : "";
      return special.empty() ? illegal(2) : Line{line("MOV", opcode == 0x4C ? "A," + special : special + ",A"), 2};
    }
    case 0x60: {
      const int code = byte(1);
      const std::string_view name = kByRegister[operation(code)];
      return name.empty() ? illegal(2) : Line{line(name, code >= 0x80 ? "A," + named(code) : named(code) + ",A"), 2};
    }
    case 0x64: {
      const std::string special = special_name((byte(1) & 7) | (byte(1) & 0x80) >> 4);
      return special.empty() ? illegal(3)
                             : Line{line(kImmediate[operation(byte(1))], special + "," + hex(byte(2), 2)), 3};
    }
    case 0x70:
      return after_70(byte(1));
    case 0x74:
      return after_74(byte(1));
    default:
      return opcode >= 0x78 ? upper(opcode) : lower(opcode);
    }
  }

private:
  static std::string text(std::string_view view) { return std::string(view); }
  static Line illegal(int length) { return {"ILLEGAL", length}; }
  static std::string named(int code) { return text(kRegisters[static_cast<std::size_t>(code & 7)]); }
  static std::size_t operation(int code) { return static_cast<std::size_t>(code >> 3 & 0x0F); }
  static std::string special_name(int index) {
    const auto at = static_cast<std::size_t>(index);
    return at < kSpecials.size() ? text(kSpecials[at]) : std::string();
  }

  [[nodiscard]] int byte(int offset) const { return peek_(static_cast<std::uint16_t>(address_ + offset)); }
  [[nodiscard]] std::string word(int offset) const { return hex(byte(offset) | byte(offset + 1) << 8, 4); }

  // DE or HL with something added, as the lower three bits of a code say it; `at` is where a byte would be.
  [[nodiscard]] Line indexed(std::string_view name, int code, int at) const {
    const auto mode = static_cast<std::size_t>(code & 7);
    const bool with_byte = mode == 3 || mode == 7;
    return {line(name, text(kIndexed[mode]) + (with_byte ? hex(byte(at), 2) : "")), with_byte ? at + 1 : at};
  }

  [[nodiscard]] Line upper(int opcode) const {
    if (opcode >= 0xC0) {
      return {line("JR", hex((address_ + 1 + (opcode & 0x1F) - (opcode & 0x20)) & 0xFFFF, 4)), 1};
    }
    if (opcode < 0x80) {
      return {line("CALF", hex(0x800 | (opcode & 7) << 8 | byte(1), 4)), 2};
    }
    if (opcode < 0xA0) {
      return {line("CALT", hex(0x80 + 2 * (opcode & 0x1F), 4)), 1};
    }
    if (const std::string_view plain = find(kPlain, opcode); !plain.empty()) {
      return {text(plain), 1};
    }
    const bool out = opcode >= 0xB0;
    const auto column = static_cast<std::size_t>(opcode & 0x0F);
    if (column < kPushed.size()) {
      return {line(out ? "PUSH" : "POP", text(kPushed[column])), 1};
    }
    if (column < 8) {
      const std::string pair = text(kPairs[column - 4]);
      return {line("DMOV", out ? pair + ",EA" : "EA," + pair), 1};
    }
    return indexed(out ? "STAX" : "LDAX", opcode, 1);
  }

  [[nodiscard]] Line lower(int opcode) const {
    if (const std::string_view plain = find(kPlain, opcode); !plain.empty()) {
      return {text(plain), 1};
    }
    const int row = opcode >> 4;
    const int column = opcode & 0x0F;
    const auto number = static_cast<std::size_t>(2 * row + (column & 1));
    if (opcode >= 0x68 && opcode < 0x70) {
      return {line("MVI", named(opcode) + "," + hex(byte(1), 2)), 2};
    }
    if (opcode >= 0x58 && opcode < 0x60) {
      return {line("BIT", std::to_string(opcode & 7) + "," + hex(byte(1), 2)), 2};
    }
    if (column == 5) {
      return {line(text(kImmediate[number]) + "W", hex(byte(1), 2) + "," + hex(byte(2), 2)), 3};
    }
    if ((column == 6 && row > 0) || column == 7) {
      return {line(kImmediate[number], "A," + hex(byte(1), 2)), 2};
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
    case 0x01:
      return {line("LDAW", hex(byte(1), 2)), 2};
    case 0x63:
      return {line("STAW", hex(byte(1), 2)), 2};
    case 0x20:
      return {line("INRW", hex(byte(1), 2)), 2};
    case 0x30:
      return {line("DCRW", hex(byte(1), 2)), 2};
    case 0x40:
      return {line("CALL", word(1)), 3};
    case 0x41:
    case 0x42:
    case 0x43:
      return {line("INR", named(opcode)), 1};
    case 0x51:
    case 0x52:
    case 0x53:
      return {line("DCR", named(opcode)), 1};
    case 0x44:
      return {line("LXI", "EA," + word(1)), 3};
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

  [[nodiscard]] Line after_48(int code) const {
    const int row = code >> 4;
    const int column = code & 0x0F;
    if (const std::string_view plain = find(kPlain48, code); !plain.empty()) {
      return {text(plain), 2};
    }
    if (row < 4 && row != 1 && column < 8 && (column & 3) != 0) {
      constexpr std::array<std::string_view, 8> kShifts = {"SLRC", "SLLC", "", "", "SLR", "SLL", "RLR", "RLL"};
      return {line(kShifts[static_cast<std::size_t>(row * 2 + (column >> 2))], named(column & 3)), 2};
    }
    if (row >= 4 && row < 8) {
      const auto event = static_cast<std::size_t>(code & 0x1F);
      const std::string_view name = event < kEvents.size() ? kEvents[event] : std::string_view{};
      return name.empty() ? illegal(2) : Line{line(row < 6 ? "SKIT" : "SKNIT", text(name)), 2};
    }
    if (row == 8 || row == 9) {
      const std::string_view name = row == 8 ? "LDEAX" : "STEAX";
      if (column >= 0x0B) {
        return indexed(name, code, 2);
      }
      if (column >= 2 && column < 6) {
        constexpr std::array<std::string_view, 4> kTwoOn = {"D", "H", "D++", "H++"};
        return {line(name, text(kTwoOn[static_cast<std::size_t>(column - 2)])), 2};
      }
    }
    return illegal(2);
  }

  [[nodiscard]] Line after_70(int code) const {
    if (code >= 0x80) {
      const std::string_view name = kByRegister[operation(code)];
      const std::string_view at = kAddresses[static_cast<std::size_t>(code & 7)];
      return name.empty() || at.empty() ? illegal(2) : Line{line(text(name) + "X", text(at)), 2};
    }
    if ((code & 0xDC) == 0x40 && (code & 3) != 0) {
      return {line(code < 0x60 ? "EADD" : "ESUB", "EA," + named(code)), 2};
    }
    if (code >= 0x68 && (code < 0x70 || code >= 0x78)) {
      const std::string at = word(2);
      return {line("MOV", code < 0x70 ? named(code) + "," + at : at + "," + named(code)), 4};
    }
    const std::string_view name = find(kWords, code);
    return name.empty() ? illegal(code < 0x40 ? 4 : 2) : Line{line(name, word(2)), 4};
  }

  [[nodiscard]] Line after_74(int code) const {
    const std::size_t number = operation(code);
    const int column = code & 7;
    if (code < 0x80) {
      return number == 0 ? illegal(3) : Line{line(kImmediate[number], named(code) + "," + hex(byte(2), 2)), 3};
    }
    if (number > 0 && column == 0) {
      return {line(text(kByRegister[number]) + "W", hex(byte(2), 2)), 3};
    }
    return number > 0 && column > 4
               ? Line{line(kWide[number], "EA," + text(kPairs[static_cast<std::size_t>(column - 4)])), 2}
               : illegal(2);
  }

  std::uint16_t address_;
  const std::function<std::uint8_t(std::uint16_t)>& peek_;
};

} // namespace

Upd7801Disassembly disassemble_upd7810(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  return Reader(address, peek).instruction();
}

} // namespace vitrine::devices

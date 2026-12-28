// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sm510/sm510_disassembler.h"

#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

using Names = std::array<std::string_view, 16>;

// Rows 0, 5 and 6 of each chip's instructions; an empty name isn't an instruction.
struct Rows {
  Names zero;
  Names five;
  Names six;
};
constexpr Rows kSm5a = {
    {"SKIP", "ATR", "SBM", "ATBP", "RM", "RM", "RM", "RM", "ADD", "ADD11", "COMA", "EXBLA", "SM", "SM", "SM", "SM"},
    {"TAL", "TB", "TC", "TAM", "TMI", "TMI", "TMI", "TMI", "TIS", "PTW", "TA0", "TABL", "TW", "DTW", "", "LBL"},
    {"COMCN", "PDTW", "WR", "WS", "INCB", "IDIV", "RC", "SC", "RMF", "SMF", "KTA", "RBM", "DECB", "COMCB", "RTN0",
     "RTN1"},
};
constexpr Rows kSm510 = {
    {"SKIP", "ATBP", "SBM", "ATPL", "RM", "RM", "RM", "RM", "ADD", "ADD11", "COMA", "EXBLA", "SM", "SM", "SM", "SM"},
    {"", "TB", "TC", "TAM", "TMI", "TMI", "TMI", "TMI", "TIS", "ATL", "TA0", "TABL", "", "CEND", "TAL", "LBL"},
    {"ATFC", "ATR", "WR", "WS", "INCB", "IDIV", "RC", "SC", "TF1", "TF4", "KTA", "ROT", "DECB", "BDC", "RTN0", "RTN1"},
};
constexpr Rows kSm511 = {
    {"ROT", "DTA", "SBM", "ATPL", "RM", "RM", "RM", "RM", "ADD", "ADD11", "COMA", "EXBLA", "SM", "SM", "SM", "SM"},
    {"KTA", "TB", "TC", "TAM", "TMI", "TMI", "TMI", "TMI", "TIS", "ATL", "TA0", "TABL", "ATX", "CEND", "TAL", "LBL"},
    {"", "PRE", "WR", "WS", "INCB", "IDIV", "RC", "SC", "TML", "TML", "TML", "TML", "DECB", "PTW", "RTN0", "RTN1"},
};
constexpr std::array<std::string_view, 8> kExtended = {"RME", "SME", "TMEL", "ATFC", "BDC", "ATBP", "CLKHI", "CLKLO"};

std::string hex(unsigned value, int digits) {
  static constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string text;
  for (int digit = digits - 1; digit >= 0; --digit) {
    text += kDigits[(value >> (4 * digit)) & 0xF];
  }
  return text;
}
std::string with(std::string_view name, const std::string& operand) { return std::string(name) + " " + operand; }

std::string extended(Sm510Model model, std::uint8_t operand) {
  if (model == Sm510Model::Sm5a) {
    return operand == 0x00 ? "CEND" : operand == 0x04 ? "DTA" : "?";
  }
  return operand >= 0x30 && operand < 0x30 + kExtended.size() ? std::string(kExtended[operand - 0x30u]) : "?";
}

std::string row_of_seven(Sm510Model model, std::uint8_t opcode, std::uint8_t operand,
                         std::uint16_t (*translate)(std::uint16_t)) {
  if (model == Sm510Model::Sm5a) {
    return with("SSR", hex(opcode & 0xFu, 1));
  }
  const bool call = model == Sm510Model::Sm510 ? opcode >= 0x7C : opcode < 0x70;
  const unsigned page = opcode & (call ? 3u : 0xFu);
  const auto address = static_cast<std::uint16_t>((operand & 0xC0u) << 4 | page << 6 | (operand & 0x3Fu));
  return with(call ? "TML" : "TL", hex(translate != nullptr ? translate(address) : address, 3));
}

} // namespace

Sm510Instruction disassemble_sm510(Sm510Model model, std::uint8_t opcode, std::uint8_t operand,
                                   std::uint16_t (*translate)(std::uint16_t address)) {
  const bool sm5a = model == Sm510Model::Sm5a;
  const bool sm510 = model == Sm510Model::Sm510;
  const unsigned low = opcode & 0xFu;
  if (opcode >= 0xC0) {
    return {with(sm5a ? "TRS" : "TM", hex(opcode & 0x3Fu, 2)), 1};
  }
  if (opcode >= 0x80) {
    return {with(sm5a ? "TR" : "T", hex(opcode & 0x3Fu, 2)), 1};
  }
  if ((opcode & 0xF0) == 0x70 || (!sm5a && !sm510 && (opcode & 0xFC) == 0x68)) {
    return {row_of_seven(model, opcode, operand, translate), sm5a ? 1 : 2};
  }
  if (opcode == (sm5a ? 0x5E : 0x60) && !sm510) {
    return {extended(model, operand), 2};
  }
  static constexpr std::array<std::string_view, 4> kExchanges = {"EXC", "EXCI", "LDA", "EXCD"};
  const Rows& rows = sm5a ? kSm5a : sm510 ? kSm510 : kSm511;
  switch (opcode >> 4) {
  case 1:
    return {with(kExchanges[low >> 2], hex(low & 3, 1)), 1};
  case 2:
    return {with("LAX", hex(low, 1)), 1};
  case 3:
    return {with("ADX", hex(low, 1)), 1};
  case 4:
    return {with("LB", hex(low, 1)), 1};
  default:
    break;
  }
  const std::string_view name = (opcode < 0x10 ? rows.zero : opcode < 0x60 ? rows.five : rows.six)[low];
  if (name.empty()) {
    return {"?", 1};
  }
  if (name == "LBL" || name == "PRE") {
    return {with(name, hex(operand, 2)), 2};
  }
  if (name == "RM" || name == "SM" || name == "TMI") {
    return {with(name, hex(low & 3, 1)), 1};
  }
  return {std::string(name), 1};
}

} // namespace vitrine::devices

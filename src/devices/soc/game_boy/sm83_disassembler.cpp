// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/game_boy/sm83_disassembler.h"

#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

using Names = std::array<std::string_view, 8>;
constexpr Names kBytes = {"b", "c", "d", "e", "h", "l", "[hl]", "a"};
constexpr Names kSums = {"add a, ", "adc a, ", "sub ", "sbc a, ", "and ", "xor ", "or ", "cp "};
constexpr Names kTurns = {"rlc ", "rrc ", "rl ", "rr ", "sla ", "sra ", "swap ", "srl "};
constexpr Names kPlain = {"rlca", "rrca", "rla", "rra", "daa", "cpl", "scf", "ccf"};
constexpr std::array<std::string_view, 4> kWords = {"bc", "de", "hl", "sp"};
constexpr std::array<std::string_view, 4> kPushed = {"bc", "de", "hl", "af"};
constexpr std::array<std::string_view, 4> kPointers = {"[bc]", "[de]", "[hl+]", "[hl-]"};
constexpr std::array<std::string_view, 4> kConditions = {"nz", "z", "nc", "c"};

std::string hex(unsigned value, int digits) {
  static constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string out = "$";
  for (int digit = digits - 1; digit >= 0; --digit) {
    out += kDigits[value >> (digit * 4) & 0xF];
  }
  return out;
}
std::string join(std::string_view first, std::string_view second, std::string_view third = "") {
  std::string out(first);
  out += second;
  out += third;
  return out;
}

struct Operands {
  unsigned at;
  unsigned byte;
  unsigned word;

  [[nodiscard]] std::string byte_text() const { return hex(byte, 2); }
  [[nodiscard]] std::string word_text() const { return hex(word, 4); }
  [[nodiscard]] std::string target() const { return hex((at + 2 + byte - ((byte & 0x80) << 1)) & 0xFFFF, 4); }
  [[nodiscard]] std::string offset() const {
    return (byte & 0x80) != 0 ? join("- ", hex(0x100 - byte, 2)) : join("+ ", hex(byte, 2));
  }
};

Sm83Disassembly low_quarter(unsigned code, const Operands& next) {
  const std::size_t middle = code >> 3 & 7;
  const std::size_t pair = code >> 4 & 3;
  const bool odd = (code & 8) != 0;
  switch (code & 7) {
  case 0:
    switch (middle) {
    case 0:
      return {"nop"};
    case 1:
      return {join("ld [", next.word_text(), "], sp"), 3};
    case 2:
      return {"stop", 2};
    case 3:
      return {join("jr ", next.target()), 2};
    default:
      return {join(join("jr ", kConditions[middle & 3], ", "), next.target()), 2};
    }
  case 1:
    return odd ? Sm83Disassembly{join("add hl, ", kWords[pair])}
               : Sm83Disassembly{join(join("ld ", kWords[pair], ", "), next.word_text()), 3};
  case 2:
    return {odd ? join("ld a, ", kPointers[pair]) : join("ld ", kPointers[pair], ", a")};
  case 3:
    return {join(odd ? "dec " : "inc ", kWords[pair])};
  case 4:
    return {join("inc ", kBytes[middle])};
  case 5:
    return {join("dec ", kBytes[middle])};
  case 6:
    return {join(join("ld ", kBytes[middle], ", "), next.byte_text()), 2};
  default:
    return {std::string(kPlain[middle])};
  }
}

Sm83Disassembly high_quarter(unsigned code, const Operands& next) {
  const std::size_t middle = code >> 3 & 7;
  const std::size_t pair = code >> 4 & 3;
  switch (code) {
  case 0xC3:
    return {join("jp ", next.word_text()), 3};
  case 0xC9:
    return {"ret"};
  case 0xCD:
    return {join("call ", next.word_text()), 3};
  case 0xD9:
    return {"reti"};
  case 0xE0:
    return {join("ldh [", next.byte_text(), "], a"), 2};
  case 0xE2:
    return {"ldh [c], a"};
  case 0xE8:
    return {join("add sp, ", (next.byte & 0x80) != 0 ? join("-", hex(0x100 - next.byte, 2)) : next.byte_text()), 2};
  case 0xE9:
    return {"jp hl"};
  case 0xEA:
    return {join("ld [", next.word_text(), "], a"), 3};
  case 0xF0:
    return {join("ldh a, [", next.byte_text(), "]"), 2};
  case 0xF2:
    return {"ldh a, [c]"};
  case 0xF3:
    return {"di"};
  case 0xF8:
    return {join("ld hl, sp ", next.offset()), 2};
  case 0xF9:
    return {"ld sp, hl"};
  case 0xFA:
    return {join("ld a, [", next.word_text(), "]"), 3};
  case 0xFB:
    return {"ei"};
  default:
    break;
  }
  const bool conditional = code < 0xE0;
  const std::string_view condition = kConditions[middle & 3];
  switch (code & 7) {
  case 0:
    return {join("ret ", condition)}; // the others are above
  case 1:
    return {join("pop ", kPushed[pair])};
  case 2:
    return {join(join("jp ", condition, ", "), next.word_text()), 3};
  case 4:
    if (conditional) {
      return {join(join("call ", condition, ", "), next.word_text()), 3};
    }
    break;
  case 5:
    if ((code & 8) == 0) {
      return {join("push ", kPushed[pair])};
    }
    break;
  case 6:
    return {join(kSums[middle], next.byte_text()), 2};
  case 7:
    return {join("rst ", hex(code & 0x38, 2))};
  default:
    break;
  }
  return {join("db ", hex(code, 2))};
}

std::string prefixed(unsigned code) {
  const std::string_view operand = kBytes[code & 7];
  const std::size_t middle = code >> 3 & 7;
  static constexpr std::array<std::string_view, 4> kBits = {"", "bit ", "res ", "set "};
  if (code < 0x40) {
    return join(kTurns[middle], operand);
  }
  return join(join(kBits[code >> 6], std::to_string(middle), ", "), operand);
}

} // namespace

Sm83Disassembly disassemble_sm83(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  const auto at = [&](unsigned offset) -> unsigned { return peek(static_cast<std::uint16_t>(address + offset)); };
  const unsigned code = at(0);
  if (code == 0x76) {
    return {"halt"};
  }
  if (code == 0xCB) {
    return {prefixed(at(1)), 2};
  }
  const Operands next{address, at(1), at(1) | at(2) << 8};
  switch (code >> 6) {
  case 0:
    return low_quarter(code, next);
  case 1:
    return {join(join("ld ", kBytes[code >> 3 & 7], ", "), kBytes[code & 7])};
  case 2:
    return {join(kSums[code >> 3 & 7], kBytes[code & 7])};
  default:
    return high_quarter(code, next);
  }
}

} // namespace vitrine::devices

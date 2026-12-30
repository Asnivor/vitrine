// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/h8300/h8300_disassembler.h"

#include <string_view>

namespace vitrine::devices {
namespace {

std::string hex(unsigned value, int digits) {
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string text = "$";
  for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4) {
    text += kDigits[value >> shift & 15];
  }
  return text;
}
std::string byte_register(unsigned index) { return "r" + std::to_string(index & 7) + ((index & 8) != 0 ? "l" : "h"); }
std::string word_register(unsigned index) { return "r" + std::to_string(index & 7); }
std::string at_short(unsigned low) { return "@" + hex(0xFF00U | low, 4); }
H8300Disassembly unknown(unsigned word) { return {"dwbe " + hex(word, 4), 2}; }

// A bit's operation on `place`; empty where there is none.
std::string on_bit(unsigned op, unsigned second, const std::string& place) {
  constexpr std::array<const char*, 4> kPlain = {"bset", "bnot", "bclr", "btst"};
  constexpr std::array<const char*, 4> kCarry = {"or", "xor", "and", "ld"};
  const std::string number = " #" + std::to_string(second >> 4 & 7) + ", " + place;
  const bool inverted = (second & 0x80) != 0;
  if (op >= 0x60 && op < 0x64) {
    return std::string(kPlain[op & 3]) + " " + byte_register(second >> 4) + ", " + place;
  }
  if (op == 0x67) {
    return (inverted ? "bist" : "bst") + number;
  }
  if (op >= 0x70 && op < 0x74 && !inverted) {
    return kPlain[op & 3] + number;
  }
  if (op >= 0x74 && op < 0x78) {
    return std::string(inverted ? "bi" : "b") + kCarry[op & 3] + number;
  }
  return {};
}

std::string move(unsigned op, unsigned second, unsigned word) {
  const bool wide = (op & 1) != 0, store = (second & 0x80) != 0;
  const std::string pointer = word_register(second >> 4);
  const std::string data = wide ? word_register(second) : byte_register(second);
  std::string place;
  switch (op >> 1 & 3) {
  case 1:
    place = "@" + hex(word, 4);
    break;
  case 2:
    place = store ? "@-" + pointer : "@" + pointer + "+";
    break;
  case 3:
    place = "@(" + hex(word, 4) + ", " + pointer + ")";
    break;
  default:
    place = "@" + pointer;
    break;
  }
  return std::string(wide ? "mov.w " : "mov.b ") + (store ? data + ", " + place : place + ", " + data);
}

} // namespace

H8300Disassembly h8300_disassemble(std::uint16_t address, const std::array<std::uint8_t, kH8300Longest>& code) {
  const unsigned op = code[0], second = code[1];
  const unsigned first_word = op << 8 | second;
  const unsigned word = static_cast<unsigned>(code[2]) << 8 | code[3];
  const std::string bytes = " " + byte_register(second >> 4) + ", " + byte_register(second);
  const std::string words = " " + word_register(second >> 4) + ", " + word_register(second);
  const std::string constant = " #" + hex(second, 2);
  const std::string target = hex((address + 2U + (second ^ 0x80U) - 0x80U) & 0xFFFE, 4);
  if (op >= 0x80) {
    constexpr std::array<const char*, 8> kNames = {"add.b", "addx", "cmp.b", "subx", "or", "xor", "and", "mov.b"};
    return {kNames[(op >> 4) - 8] + constant + ", " + byte_register(op), 2};
  }
  switch (op >> 4) {
  case 0x2:
    return {"mov.b " + at_short(second) + ", " + byte_register(op), 2};
  case 0x3:
    return {"mov.b " + byte_register(op) + ", " + at_short(second), 2};
  case 0x4: {
    constexpr std::array<const char*, 16> kNames = {"bra", "brn", "bhi", "bls", "bcc", "bcs", "bne", "beq",
                                                    "bvc", "bvs", "bpl", "bmi", "bge", "blt", "bgt", "ble"};
    return {std::string(kNames[op & 15]) + " " + target, 2};
  }
  default:
    break;
  }
  if (op >= 0x68 && op < 0x70) {
    return {move(op, second, word), (op & 2) != 0 ? 4 : 2};
  }
  if (op >= 0x60 && op < 0x78) {
    std::string text = on_bit(op, second, byte_register(second));
    return text.empty() ? unknown(first_word) : H8300Disassembly{std::move(text), 2};
  }
  switch (op) {
  case 0x00:
    return {"nop", 2};
  case 0x01:
    return {"sleep", 2};
  case 0x02:
    return {"stc ccr, " + byte_register(second), 2};
  case 0x03:
    return {"ldc " + byte_register(second) + ", ccr", 2};
  case 0x04:
    return {"orc" + constant + ", ccr", 2};
  case 0x05:
    return {"xorc" + constant + ", ccr", 2};
  case 0x06:
    return {"andc" + constant + ", ccr", 2};
  case 0x07:
    return {"ldc" + constant + ", ccr", 2};
  case 0x08:
    return {"add.b" + bytes, 2};
  case 0x09:
    return {"add.w" + words, 2};
  case 0x0A:
    return {"inc " + byte_register(second), 2};
  case 0x0B:
    return {std::string("adds #") + ((second & 0x80) != 0 ? "2, " : "1, ") + word_register(second), 2};
  case 0x0C:
    return {"mov.b" + bytes, 2};
  case 0x0D:
    return {"mov.w" + words, 2};
  case 0x0E:
    return {"addx" + bytes, 2};
  case 0x0F:
    return {"daa " + byte_register(second), 2};
  case 0x10:
  case 0x11:
  case 0x12:
  case 0x13: {
    constexpr std::array<const char*, 8> kNames = {"shll", "shal", "shlr", "shar", "rotxl", "rotl", "rotxr", "rotr"};
    return {std::string(kNames[(op & 3) * 2 + (second >> 7)]) + " " + byte_register(second), 2};
  }
  case 0x14:
    return {"or" + bytes, 2};
  case 0x15:
    return {"xor" + bytes, 2};
  case 0x16:
    return {"and" + bytes, 2};
  case 0x17:
    return {((second & 0x80) != 0 ? "neg " : "not ") + byte_register(second), 2};
  case 0x18:
    return {"sub.b" + bytes, 2};
  case 0x19:
    return {"sub.w" + words, 2};
  case 0x1A:
    return {"dec " + byte_register(second), 2};
  case 0x1B:
    return {std::string("subs #") + ((second & 0x80) != 0 ? "2, " : "1, ") + word_register(second), 2};
  case 0x1C:
    return {"cmp.b" + bytes, 2};
  case 0x1D:
    return {"cmp.w" + words, 2};
  case 0x1E:
    return {"subx" + bytes, 2};
  case 0x1F:
    return {"das " + byte_register(second), 2};
  case 0x50:
    return {"mulxu " + byte_register(second >> 4) + ", " + word_register(second), 2};
  case 0x51:
    return {"divxu " + byte_register(second >> 4) + ", " + word_register(second), 2};
  case 0x54:
    return {"rts", 2};
  case 0x55:
    return {"bsr " + target, 2};
  case 0x56:
    return {"rte", 2};
  case 0x59:
    return {"jmp @" + word_register(second >> 4), 2};
  case 0x5A:
    return {"jmp " + hex(word, 4), 4};
  case 0x5B:
    return {"jmp @@" + hex(second, 2), 2};
  case 0x5D:
    return {"jsr @" + word_register(second >> 4), 2};
  case 0x5E:
    return {"jsr " + hex(word, 4), 4};
  case 0x5F:
    return {"jsr @@" + hex(second, 2), 2};
  case 0x79:
    return {"mov.w #" + hex(word, 4) + ", " + word_register(second), 4};
  case 0x7B:
    return {"eepmov", 4};
  case 0x7C:
  case 0x7D:
  case 0x7E:
  case 0x7F: {
    std::string text = on_bit(code[2], code[3], op < 0x7E ? "@" + word_register(second >> 4) : at_short(second));
    return text.empty() ? unknown(first_word) : H8300Disassembly{std::move(text), 4};
  }
  default:
    return unknown(first_word);
  }
}

} // namespace vitrine::devices

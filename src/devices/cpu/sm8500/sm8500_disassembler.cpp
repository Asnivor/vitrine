// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sm8500/sm8500_disassembler.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr std::array<const char*, 9> kSums = {"cmp", "add", "sub", "adc", "sbc", "and", "or", "xor", "mov"};
constexpr std::array<const char*, 16> kUnary = {"clr", "neg", "com", "rr",  "rl", "rrc",  "rlc",  "srl",
                                                "inc", "dec", "sra", "sll", "da", "swap", "push", "pop"};
constexpr std::array<const char*, 16> kConditions = {"f", "lt", "le", "ule", "ov",  "mi", "z",  "c",
                                                     "t", "ge", "gt", "ugt", "nov", "pl", "nz", "nc"};
constexpr std::array<const char*, 4> kBitSums = {"bcmp", "band", "bor", "bxor"};
constexpr std::array<int, 8> kPairs = {0, 8, 2, 10, 4, 12, 6, 14};

std::string hex(unsigned value, int digits) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string text;
  for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4) {
    text += kDigits[value >> shift & 15];
  }
  return text + "h";
}
std::string byte_name(unsigned number) { return "r" + std::to_string(number & 7); }
std::string pair_name(unsigned code) { return "rr" + std::to_string(kPairs[code & 7]); }
std::string bit_name(unsigned number) { return ", #" + std::to_string(number & 7); }
std::string condition(unsigned op) { return (op & 15) == 8 ? "" : std::string(kConditions[op & 15]) + ", "; }

std::string control(unsigned op) {
  switch (op) {
  case 0xF0:
    return "stop";
  case 0xF1:
    return "halt";
  case 0xF8:
    return "ret";
  case 0xF9:
    return "iret";
  case 0xFA:
    return "clrc";
  case 0xFB:
    return "comc";
  case 0xFC:
    return "setc";
  case 0xFD:
    return "ei";
  case 0xFE:
    return "di";
  case 0xFF:
    return "nop";
  default:
    return {};
  }
}

class Reader {
public:
  Reader(std::uint16_t address, const std::array<std::uint8_t, kSm8500Longest>& code)
      : address_(address), code_(code) {}

  Sm8500Disassembly read() {
    std::string text = first();
    if (text.empty()) {
      at_ = 1;
      text = "db " + hex(code_[0], 2);
    }
    return {text, at_};
  }

private:
  unsigned next() { return code_[static_cast<std::size_t>(at_++) % kSm8500Longest]; }
  unsigned next_word() {
    const unsigned high = next();
    return high << 8 | next();
  }
  std::string file() { return hex(next(), 2); }
  std::string constant() { return "#" + file(); }
  std::string wide_constant() { return "#" + hex(next_word(), 4); }
  std::string target() {
    const auto distance = static_cast<std::int8_t>(next());
    return hex(static_cast<std::uint16_t>(address_ + at_ + distance), 4);
  }
  std::string source_first(const std::string& name) {
    const std::string source = file();
    return name + " " + file() + ", " + source;
  }
  std::string constant_first(const std::string& name) {
    const std::string value = constant();
    return name + " " + file() + ", " + value;
  }
  std::string constant_last(const std::string& name, bool wide) {
    const std::string index = file();
    return name + " " + index + ", " + (wide ? wide_constant() : constant());
  }

  // The place in the memory that a mode and a register stand for.
  std::string place(unsigned which, bool far) {
    const std::string name = far ? pair_name(which) : byte_name(which);
    switch (which >> 6) {
    case 0:
      return "@" + name;
    case 1:
      return "(" + name + ")+";
    case 2: {
      const std::string offset = far ? hex(next_word(), 4) : file();
      return (which & 7) == 0 ? "@" + offset : offset + "(" + name + ")";
    }
    default:
      return "-(" + name + ")";
    }
  }
  std::string bit_place(unsigned which) {
    const std::string offset = file();
    return ((which >> 3 & 7) != 0 ? offset + "(" + byte_name(which >> 3) + ")" : "@FF" + offset) + bit_name(which);
  }

  std::string first() {
    const unsigned op = next();
    const bool upper = (op & 8) != 0;
    switch (op >> 4) {
    case 0x0:
      return std::string(kUnary[op & 15]) + " " + file();
    case 0x1:
      return group_10(op);
    case 0x2:
    case 0x3:
      return group_20(op);
    case 0x4:
      return group_40(op);
    case 0x5:
      return group_50(op);
    case 0x6: {
      const std::string name = std::string(kSums[op & 7]) + "w";
      return upper ? constant_last(name, true) : source_first(name);
    }
    case 0x7:
      return upper ? "movw " + pair_name(op) + ", " + wide_constant() : "dbnz " + byte_name(op) + ", " + target();
    case 0x8: {
      const std::string index = file();
      return (upper ? "bbs " : "bbc ") + index + bit_name(op) + ", " + target();
    }
    case 0x9:
      return "jmp " + condition(op) + hex(next_word(), 4);
    case 0xA:
      return (upper ? "bset " : "bclr ") + file() + bit_name(op);
    case 0xB:
      return upper ? "mov " + file() + ", " + byte_name(op) : "mov " + byte_name(op) + ", " + file();
    case 0xC:
      return "mov " + (upper ? hex(0x10 + (op & 7), 2) : byte_name(op)) + ", " + constant();
    case 0xD:
      return "br " + condition(op) + target();
    case 0xE:
      return "cals " + hex(0x1000 | (op & 15) << 8 | next(), 4);
    default:
      return control(op);
    }
  }

  std::string group_10(unsigned op) {
    const unsigned which = next();
    if (op < 0x18) {
      return std::string(kSums[op & 7]) + " " + byte_name(which >> 3) + ", " + byte_name(which);
    }
    switch (op) {
    case 0x18:
      return "incw " + hex(which, 2);
    case 0x19:
      return "decw " + hex(which, 2);
    case 0x1A:
    case 0x1B:
      return std::string(kUnary[(op & 1) << 3 | (which & 7)]) + " @" + byte_name(which >> 3);
    case 0x1C:
      return "bclr " + bit_place(which);
    case 0x1D:
      return "bset " + bit_place(which);
    case 0x1E:
      return "pushw " + hex(which, 2);
    default:
      return "popw " + hex(which, 2);
    }
  }

  std::string group_20(unsigned op) {
    constexpr unsigned kLoad = 8, kStore = 9, kLoadPair = 10, kStorePair = 11;
    const bool far = op >= 0x30;
    const unsigned kind = op & 15;
    if (kind <= (far ? kStorePair : kStore)) {
      const unsigned which = next();
      const std::string memory = place(which, far);
      const std::string name = kind >= kLoadPair ? pair_name(which >> 3) : byte_name(which >> 3);
      const std::string word = kind >= kLoadPair ? "movw" : kSums[std::min(kind, kLoad)];
      return word + " " + ((kind & 1) != 0 && kind > kLoad ? memory + ", " + name : name + ", " + memory);
    }
    switch (op) {
    case 0x2A:
    case 0x2B: {
      const std::string memory = bit_place(next());
      return (op == 0x2A ? "bbc " : "bbs ") + memory + ", " + target();
    }
    case 0x2C:
      return "exts " + file();
    case 0x2E:
      return "mov 1Eh, " + constant();
    case 0x2F:
      return constant_last("btst", false);
    case 0x3C: {
      const unsigned which = next();
      return "movw " + pair_name(which >> 3) + ", " + pair_name(which);
    }
    case 0x3E:
    case 0x3F:
      return far_jump(op == 0x3E ? "jmp " : "call ");
    default:
      return {};
    }
  }
  std::string far_jump(const std::string& name) {
    const unsigned which = next();
    if (which >> 6 == 0) {
      return name + pair_name(which);
    }
    if (which >> 6 != 1) {
      return {};
    }
    const std::string table = name + "@" + hex(next_word(), 4);
    return (which >> 3 & 7) != 0 ? table + "(" + byte_name(which >> 3) + ")" : table;
  }

  std::string group_40(unsigned op) {
    if (op <= 0x48) {
      return source_first(kSums[op & 15]);
    }
    switch (op) {
    case 0x49:
      return "call " + hex(next_word(), 4);
    case 0x4A:
      return source_first("movw");
    case 0x4B:
      return constant_last("movw", true);
    case 0x4C:
      return source_first("mult");
    case 0x4D:
      return constant_first("mult");
    default:
      break;
    }
    const unsigned which = next();
    const std::string bit = file() + bit_name(which);
    if (op == 0x4F) {
      return std::string(kBitSums[which >> 6]) + " bf, " + bit;
    }
    return (which & 0x40) != 0 ? "bmov " + bit + ", bf" : "bmov bf, " + bit;
  }

  std::string group_50(unsigned op) {
    if (op <= 0x58) {
      return constant_first(kSums[op & 15]);
    }
    switch (op) {
    case 0x5A:
    case 0x5B: {
      const std::string memory = place(next(), false);
      return (op == 0x5A ? "cmp " : "mov ") + memory + ", " + constant();
    }
    case 0x5C:
      return source_first("div");
    case 0x5D:
      return constant_first("div");
    case 0x5E:
    case 0x5F: {
      const std::string start = constant_last("movm", false);
      return start + ", " + (op == 0x5E ? file() : constant());
    }
    default:
      return {};
    }
  }

  std::uint16_t address_;
  const std::array<std::uint8_t, kSm8500Longest>& code_;
  int at_ = 0;
};

} // namespace

Sm8500Disassembly sm8500_disassemble(std::uint16_t address, const std::array<std::uint8_t, kSm8500Longest>& code) {
  return Reader(address, code).read();
}

} // namespace vitrine::devices

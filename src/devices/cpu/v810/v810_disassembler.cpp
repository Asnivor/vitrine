// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/v810/v810_disassembler.h"

#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr const char* kUnknown = "???";

std::string hex(std::uint32_t value, int digits) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string text;
  for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4) {
    text += kDigits[value >> shift & 15];
  }
  return text + "h";
}

std::string reg(std::uint32_t index) {
  switch (index & 31) {
  case 3:
    return "sp";
  case 4:
    return "gp";
  case 5:
    return "tp";
  case 31:
    return "lp";
  default:
    return "r" + std::to_string(index & 31);
  }
}

std::int32_t extend(std::uint32_t value, unsigned bits) {
  const std::uint32_t sign = 1U << (bits - 1);
  return static_cast<std::int32_t>((value ^ sign) - sign);
}

std::string system_register(std::uint32_t index) {
  static constexpr std::array<const char*, 8> kLow = {"eipc", "eipsw", "fepc", "fepsw", "ecr", "psw", "pir", "tkcw"};
  if (index < kLow.size()) {
    return kLow[index];
  }
  return index == 24 ? "chcw" : (index == 25 ? "adtre" : "sr" + std::to_string(index));
}

std::string memory(std::uint32_t code, std::uint32_t extra) {
  return std::to_string(extend(extra & 0xFFFF, 16)) + "[" + reg(code) + "]";
}

std::string short_form(std::uint32_t code, bool nvc) {
  static constexpr std::array<const char*, 16> kRegisters = {"mov", "add", "sub",  "cmp",  "shl", "shr", "jmp", "sar",
                                                             "mul", "div", "mulu", "divu", "or",  "and", "xor", "not"};
  static constexpr std::array<const char*, 16> kStrings = {
      "sch0bsu", "sch0bsd", "sch1bsu", "sch1bsd", nullptr,  nullptr,   nullptr,   nullptr,
      "orbsu",   "andbsu",  "xorbsu",  "movbsu",  "ornbsu", "andnbsu", "xornbsu", "notbsu"};
  static constexpr std::array<const char*, 16> kConditions = {"v",  "c",  "z",  "nh", "n", "t", "lt", "le",
                                                              "nv", "nc", "nz", "h",  "p", "f", "ge", "gt"};
  const std::uint32_t operation = code >> 10 & 63;
  const std::uint32_t low = code & 31;
  const std::string target = reg(code >> 5);
  if (operation == 6) {
    return "jmp [" + reg(low) + "]";
  }
  if (operation < kRegisters.size()) {
    return std::string(kRegisters[operation]) + " " + reg(low) + ", " + target;
  }
  const std::string value = std::to_string(extend(low, 5)) + ", " + target;
  const std::string count = std::to_string(low) + ", " + target;
  switch (operation) {
  case 0x10:
    return "mov " + value;
  case 0x11:
    return "add " + value;
  case 0x12:
    return std::string("setf ") + kConditions[low & 15] + ", " + target;
  case 0x13:
    return "cmp " + value;
  case 0x14:
    return "shl " + count;
  case 0x15:
    return "shr " + count;
  case 0x16:
    return nvc ? "cli" : kUnknown;
  case 0x17:
    return "sar " + count;
  case 0x18:
    return "trap " + std::to_string(low);
  case 0x19:
    return "reti";
  case 0x1A:
    return "halt";
  case 0x1C:
    return "ldsr " + target + ", " + system_register(low);
  case 0x1D:
    return "stsr " + system_register(low) + ", " + target;
  case 0x1E:
    return nvc ? "sei" : kUnknown;
  case 0x1F:
    return low < kStrings.size() && kStrings[low] != nullptr ? kStrings[low] : kUnknown;
  default:
    return kUnknown;
  }
}

std::string float_form(std::uint32_t code, std::uint32_t extra, bool nvc) {
  static constexpr std::array<const char*, 13> kNames = {"cmpf.s", nullptr,   "cvt.ws", "cvt.sw", "addf.s",
                                                         "subf.s", "mulf.s",  "divf.s", "xb",     "xh",
                                                         "rev",    "trnc.sw", "mpyhw"};
  const std::uint32_t which = extra >> 10 & 63;
  if (which >= kNames.size() || kNames[which] == nullptr || (!nvc && which >= 8 && which != 0x0B)) {
    return kUnknown;
  }
  const std::string name = std::string(kNames[which]) + " ";
  return which == 8 || which == 9 ? name + reg(code >> 5) : name + reg(code) + ", " + reg(code >> 5);
}

std::string long_form(std::uint32_t address, std::uint32_t code, std::uint32_t extra, bool nvc) {
  static constexpr std::array<const char*, 8> kValues = {"movea", "addi", nullptr, nullptr,
                                                         "ori",   "andi", "xori",  "movhi"};
  static constexpr std::array<const char*, 16> kMemory = {"ld.b",  "ld.h",  nullptr, "ld.w", "st.b", "st.h",
                                                          nullptr, "st.w",  "in.b",  "in.h", "caxi", "in.w",
                                                          "out.b", "out.h", nullptr, "out.w"};
  const std::uint32_t operation = code >> 10 & 63;
  if (operation == 0x3E) {
    return float_form(code, extra, nvc);
  }
  if (operation == 0x2A || operation == 0x2B) {
    const auto distance = static_cast<std::uint32_t>(extend((code & 0x3FF) << 16 | (extra & 0xFFFF), 26));
    return (operation == 0x2A ? "jr " : "jal ") + hex((address + distance) & ~1U, 8);
  }
  const std::string target = reg(code >> 5);
  if (operation < 0x30) {
    const bool plain = operation < 0x2A; // movea and addi are the ones with a sign
    const std::string value = plain ? std::to_string(extend(extra & 0xFFFF, 16)) : hex(extra & 0xFFFF, 4);
    return std::string(kValues[operation - 0x28]) + " " + value + ", " + reg(code) + ", " + target;
  }
  const char* name = kMemory[operation - 0x30];
  if (name == nullptr) {
    return kUnknown;
  }
  const bool stores = (operation & 4) != 0;
  return stores ? std::string(name) + " " + target + ", " + memory(code, extra)
                : std::string(name) + " " + memory(code, extra) + ", " + target;
}

} // namespace

V810Disassembly v810_disassemble(std::uint32_t address, std::uint32_t code, std::uint32_t extra, bool nvc) {
  static constexpr std::array<const char*, 16> kBranches = {"bv",  "bl",  "be",  "bnh", "bn", "br",  "blt", "ble",
                                                            "bnv", "bnl", "bne", "bh",  "bp", "nop", "bge", "bgt"};
  const std::uint32_t operation = code >> 10 & 63;
  if (operation >> 3 == 4) {
    const std::uint32_t which = code >> 9 & 15;
    const auto distance = static_cast<std::uint32_t>(extend(code & 0x1FF, 9));
    const std::string to = which == 13 ? "" : " " + hex((address + distance) & ~1U, 8);
    return {kBranches[which] + to, 2};
  }
  if (operation < 0x20) {
    return {short_form(code, nvc), 2};
  }
  return {long_form(address, code, extra, nvc), 4};
}

} // namespace vitrine::devices

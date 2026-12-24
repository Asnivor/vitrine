// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/cdp1802/cdp1802_disassembler.h"

#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

// The opcodes by their upper digit, where the lower one is a register.
constexpr std::array<const char*, 16> kRegisterOps = {"LDN", "INC", "DEC", nullptr, "LDA",   "STR", nullptr, nullptr,
                                                      "GLO", "GHI", "PLO", "PHI",   nullptr, "SEP", "SEX",   nullptr};
constexpr std::array<const char*, 16> kShortBranches = {"BR",  "BQ",  "BZ",  "BDF", "B1",  "B2",  "B3",  "B4",
                                                        "SKP", "BNQ", "BNZ", "BNF", "BN1", "BN2", "BN3", "BN4"};
constexpr std::array<const char*, 16> kControl = {"RET", "DIS",  "LDXA", "STXD", "ADC",  "SDB",  "SHRC", "SMB",
                                                  "SAV", "MARK", "REQ",  "SEQ",  "ADCI", "SDBI", "SHLC", "SMBI"};
constexpr std::array<const char*, 16> kLong = {"LBR",  "LBQ",  "LBZ",  "LBDF", "NOP",  "LSNQ", "LSNZ", "LSNF",
                                               "LSKP", "LBNQ", "LBNZ", "LBNF", "LSIE", "LSQ",  "LSZ",  "LSDF"};
constexpr std::array<const char*, 16> kLogic = {"LDX", "OR",  "AND", "XOR", "ADD", "SD",  "SHR", "SM",
                                                "LDI", "ORI", "ANI", "XRI", "ADI", "SDI", "SHL", "SMI"};

std::string hex(unsigned value, int digits) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out(static_cast<std::size_t>(digits), '0');
  for (int index = digits - 1; index >= 0; --index) {
    out[static_cast<std::size_t>(index)] = kDigits[value & 0xF];
    value >>= 4;
  }
  return out + "h";
}

} // namespace

Cdp1802Disassembly disassemble_cdp1802(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read) {
  const std::uint8_t opcode = read(address);
  const std::size_t upper = opcode >> 4;
  const std::size_t n = opcode & 0xF;
  const auto next = [&](int offset) -> unsigned { return read(static_cast<std::uint16_t>(address + offset)); };

  switch (upper) {
  case 0x3: {
    if (n == 0x8) {
      return {"SKP", 1}; // the byte skipped is often an instruction of its own
    }
    const auto page = static_cast<unsigned>((address + 1) & 0xFF00);
    return {std::string(kShortBranches[n]) + " " + hex(page | next(1), 4), 2};
  }
  case 0x6:
    if (n == 0) {
      return {"IRX", 1};
    }
    if (n == 0x8) {
      return {"DB 68h", 1};
    }
    return {std::string(n < 0x8 ? "OUT " : "INP ") + static_cast<char>('0' + (n & 7)), 1};
  case 0x7: {
    const bool immediate = n == 0xC || n == 0xD || n == 0xF;
    return immediate ? Cdp1802Disassembly{std::string(kControl[n]) + " " + hex(next(1), 2), 2}
                     : Cdp1802Disassembly{kControl[n], 1};
  }
  case 0xC:
    if ((n & 4) != 0 || n == 0x8) {
      return {kLong[n], 1};
    }
    return {std::string(kLong[n]) + " " + hex((next(1) << 8) | next(2), 4), 3};
  case 0xF: {
    const bool immediate = n >= 0x8 && n != 0xE;
    return immediate ? Cdp1802Disassembly{std::string(kLogic[n]) + " " + hex(next(1), 2), 2}
                     : Cdp1802Disassembly{kLogic[n], 1};
  }
  default:
    if (opcode == 0x00) {
      return {"IDL", 1};
    }
    return {std::string(kRegisterOps[upper]) + " R" + "0123456789ABCDEF"[n], 1};
  }
}

} // namespace vitrine::devices

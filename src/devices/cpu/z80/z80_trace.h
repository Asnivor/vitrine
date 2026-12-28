// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/Z80A.cs (State, TraceHeader)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/z80/z80_disassembler.h"

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>

namespace vitrine::devices {

// BizHawk's Z80 trace line, so a Vitrine trace can be diffed against a BizHawk one.
inline constexpr const char* kZ80TraceHeader =
    "Z80A: PC, machine code, mnemonic, operands, registers (AF, BC, DE, HL, IX, IY, SP, Cy), flags (CNP3H5ZS)";

// "8000: 3E 3F        LD A, 3Fh                 "
[[nodiscard]] inline std::string z80_trace_disassembly(std::uint16_t pc, const std::function<std::uint8_t(std::uint16_t)>& read) {
  const auto d = disassemble_z80(pc, read);
  std::string bytes;
  for (int i = 0; i < d.length; ++i) {
    char b[4];
    std::snprintf(b, sizeof b, "%02X", read(static_cast<std::uint16_t>(pc + i)));
    bytes += (i == 0 ? "" : " ") + std::string(b);
  }
  char line[96];
  std::snprintf(line, sizeof line, "%04X: %-12s %-26s", pc, bytes.c_str(), d.text.c_str());
  return line;
}

// "AF:0044 BC:... SP:FF4A Cy:1234 cnp-h-Zse"
template <class Cpu>
[[nodiscard]] std::string z80_trace_registers(const Cpu& c) {
  const auto flag = [](bool on, char yes, char no) { return on ? yes : no; };
  char line[160];
  std::snprintf(line, sizeof line, "AF:%04X BC:%04X DE:%04X HL:%04X IX:%04X IY:%04X SP:%04X Cy:%lld %c%c%c%c%c%c%c%c%c",
                c.reg16(Cpu::F, Cpu::A), c.reg16(Cpu::C, Cpu::B), c.reg16(Cpu::E, Cpu::D), c.reg16(Cpu::L, Cpu::H),
                c.reg16(Cpu::Ixl, Cpu::Ixh), c.reg16(Cpu::Iyl, Cpu::Iyh), c.reg16(Cpu::SPl, Cpu::SPh),
                static_cast<long long>(c.TotalExecutedCycles), flag(c.FlagC, 'C', 'c'), flag(c.FlagN, 'N', 'n'),
                flag(c.FlagP, 'P', 'p'), flag(c.Flag3, '3', '-'), flag(c.FlagH, 'H', 'h'), flag(c.Flag5, '5', '-'),
                flag(c.FlagZ, 'Z', 'z'), flag(c.FlagS, 'S', 's'), flag(c.FlagI, 'E', 'e'));
  return line;
}

} // namespace vitrine::devices

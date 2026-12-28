// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/CPUs/Z80A/NewDisassembler.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/cpu/z80/z80_disassembler.h"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace vitrine::devices {

namespace {

#include "devices/cpu/z80/z80_disasm_tables.inl"

void replace_all(std::string& s, const std::string& from, const std::string& to) {
  for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) {
    s.replace(at, from.size(), to);
  }
}

std::string hex(unsigned value, int digits) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "%0*Xh", digits, value);
  return buf;
}

} // namespace

Z80Disassembly disassemble_z80(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read) {
  auto addr = address;
  const auto next = [&] { return read(addr++); };
  int extra = 0;
  std::uint8_t op = next();
  const char* format = nullptr;
  switch (op) {
  case 0xCB: format = kMnemonicsCB[next()]; break;
  case 0xED: format = kMnemonicsED[next()]; break;
  case 0xDD:
  case 0xFD: {
    const bool ix = op == 0xDD;
    op = next();
    if (op == 0xCB) {
      // DD CB d op: the opcode follows the displacement
      format = (ix ? kMnemonicsDDCB : kMnemonicsFDCB)[read(addr + 1)];
      extra = 1;
    } else if (op == 0xED) {
      format = kMnemonicsED[op];
    } else {
      format = (ix ? kMnemonicsDD : kMnemonicsFD)[op];
    }
    break;
  }
  default: format = kMnemonics[op]; break;
  }

  // Operand bytes in instruction order: the displacement, then any immediate.
  std::string text = format;
  replace_all(text, "+d", "d");
  if (text.find('d') != std::string::npos) {
    const auto d = static_cast<std::int8_t>(next());
    replace_all(text, "d", std::string(1, d < 0 ? '-' : '+') + hex(static_cast<unsigned>(std::abs(d)), 2));
  }
  addr = static_cast<std::uint16_t>(addr + extra);
  if (text.find("nn") != std::string::npos) {
    const unsigned lo = next();
    const unsigned hi = next();
    replace_all(text, "nn", hex(lo | (hi << 8), 4));
  } else if (text.find('n') != std::string::npos) {
    replace_all(text, "n", hex(next(), 2));
  }
  return {text, static_cast<std::uint16_t>(addr - address)};  // wraps at &FFFF like the CPU
}

Z80Disassembly disassemble_z80n(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read) {
  constexpr std::uint8_t kExtended = 0xED;
  struct Mnemonic {
    std::uint8_t opcode;
    const char* text;
    int length;
  };
  static constexpr Mnemonic kMnemonicsNext[] = {
      {0x23, "SWAPNIB", 2},    {0x24, "MIRROR A", 2},   {0x27, "TEST ", 3},       {0x28, "BSLA DE, B", 2},
      {0x29, "BSRA DE, B", 2}, {0x2A, "BSRL DE, B", 2}, {0x2B, "BSRF DE, B", 2},  {0x2C, "BRLC DE, B", 2},
      {0x30, "MUL D, E", 2},   {0x31, "ADD HL, A", 2},  {0x32, "ADD DE, A", 2},   {0x33, "ADD BC, A", 2},
      {0x34, "ADD HL, ", 4},   {0x35, "ADD DE, ", 4},   {0x36, "ADD BC, ", 4},    {0x8A, "PUSH ", 4},
      {0x90, "OUTINB", 2},     {0x91, "NEXTREG ", 4},   {0x92, "NEXTREG ", 3},    {0x93, "PIXELDN", 2},
      {0x94, "PIXELAD", 2},    {0x95, "SETAE", 2},      {0x98, "JP (C)", 2},      {0xA4, "LDIX", 2},
      {0xA5, "LDWS", 2},       {0xAC, "LDDX", 2},       {0xB4, "LDIRX", 2},       {0xB7, "LDPIRX", 2},
      {0xBC, "LDDRX", 2},
  };
  if (read(address) != kExtended) {
    return disassemble_z80(address, read);
  }
  const auto byte = [&](int offset) { return unsigned{read(static_cast<std::uint16_t>(address + offset))}; };
  const auto opcode = byte(1);
  for (const auto& mnemonic : kMnemonicsNext) {
    if (mnemonic.opcode != opcode) {
      continue;
    }
    std::string text = mnemonic.text;
    if (opcode == 0x91) {
      text += hex(byte(2), 2) + ", " + hex(byte(3), 2);
    } else if (opcode == 0x92) {
      text += hex(byte(2), 2) + ", A";
    } else if (opcode == 0x8A) { // (its high byte comes first)
      text += hex((byte(2) << 8) | byte(3), 4);
    } else if (mnemonic.length == 4) {
      text += hex(byte(2) | (byte(3) << 8), 4);
    } else if (mnemonic.length == 3) {
      text += hex(byte(2), 2);
    }
    return {text, mnemonic.length};
  }
  return disassemble_z80(address, read);
}

} // namespace vitrine::devices

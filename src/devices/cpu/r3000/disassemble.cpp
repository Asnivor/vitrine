// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/cpu/r3000/r3000.h"

#include <format>

namespace vitrine::devices {

std::string R3000::disassemble(std::uint32_t address, std::uint32_t word) {
  const unsigned op = word >> 26;
  const unsigned rs = (word >> 21) & 31;
  const unsigned rt = (word >> 16) & 31;
  const unsigned rd = (word >> 11) & 31;
  const auto offset = static_cast<std::int16_t>(word);
  const auto target = address + 4 + static_cast<std::uint32_t>(offset) * 4;
  if (word == 0) {
    return "nop";
  }
  switch (op) {
  case 0:
    switch (word & 63) {
    case 0x00:
      return std::format("sll r{}, r{}, {}", rd, rt, (word >> 6) & 31);
    case 0x02:
      return std::format("srl r{}, r{}, {}", rd, rt, (word >> 6) & 31);
    case 0x03:
      return std::format("sra r{}, r{}, {}", rd, rt, (word >> 6) & 31);
    case 0x04:
      return std::format("sllv r{}, r{}, r{}", rd, rt, rs);
    case 0x06:
      return std::format("srlv r{}, r{}, r{}", rd, rt, rs);
    case 0x07:
      return std::format("srav r{}, r{}, r{}", rd, rt, rs);
    case 0x08:
      return std::format("jr r{}", rs);
    case 0x09:
      return std::format("jalr r{}, r{}", rd, rs);
    case 0x0c:
      return "syscall";
    case 0x0d:
      return "break";
    case 0x10:
      return std::format("mfhi r{}", rd);
    case 0x11:
      return std::format("mthi r{}", rs);
    case 0x12:
      return std::format("mflo r{}", rd);
    case 0x13:
      return std::format("mtlo r{}", rs);
    case 0x18:
      return std::format("mult r{}, r{}", rs, rt);
    case 0x19:
      return std::format("multu r{}, r{}", rs, rt);
    case 0x1a:
      return std::format("div r{}, r{}", rs, rt);
    case 0x1b:
      return std::format("divu r{}, r{}", rs, rt);
    case 0x20:
      return std::format("add r{}, r{}, r{}", rd, rs, rt);
    case 0x21:
      return std::format("addu r{}, r{}, r{}", rd, rs, rt);
    case 0x22:
      return std::format("sub r{}, r{}, r{}", rd, rs, rt);
    case 0x23:
      return std::format("subu r{}, r{}, r{}", rd, rs, rt);
    case 0x24:
      return std::format("and r{}, r{}, r{}", rd, rs, rt);
    case 0x25:
      return std::format("or r{}, r{}, r{}", rd, rs, rt);
    case 0x26:
      return std::format("xor r{}, r{}, r{}", rd, rs, rt);
    case 0x27:
      return std::format("nor r{}, r{}, r{}", rd, rs, rt);
    case 0x2a:
      return std::format("slt r{}, r{}, r{}", rd, rs, rt);
    case 0x2b:
      return std::format("sltu r{}, r{}, r{}", rd, rs, rt);
    }
    break;
  case 1:
    return std::format("{}{} r{}, 0x{:08x}", (rt & 1) != 0 ? "bgez" : "bltz", (rt & 30) == 16 ? "al" : "", rs, target);
  case 0x02:
    return std::format("j 0x{:08x}", ((address + 4) & 0xf0000000) | ((word & 0x03ffffff) << 2));
  case 0x03:
    return std::format("jal 0x{:08x}", ((address + 4) & 0xf0000000) | ((word & 0x03ffffff) << 2));
  case 0x04:
    return std::format("beq r{}, r{}, 0x{:08x}", rs, rt, target);
  case 0x05:
    return std::format("bne r{}, r{}, 0x{:08x}", rs, rt, target);
  case 0x06:
    return std::format("blez r{}, 0x{:08x}", rs, target);
  case 0x07:
    return std::format("bgtz r{}, 0x{:08x}", rs, target);
  case 0x08:
    return std::format("addi r{}, r{}, {}", rt, rs, offset);
  case 0x09:
    return std::format("addiu r{}, r{}, {}", rt, rs, offset);
  case 0x0a:
    return std::format("slti r{}, r{}, {}", rt, rs, offset);
  case 0x0b:
    return std::format("sltiu r{}, r{}, {}", rt, rs, offset);
  case 0x0c:
    return std::format("andi r{}, r{}, 0x{:04x}", rt, rs, word & 0xffff);
  case 0x0d:
    return std::format("ori r{}, r{}, 0x{:04x}", rt, rs, word & 0xffff);
  case 0x0e:
    return std::format("xori r{}, r{}, 0x{:04x}", rt, rs, word & 0xffff);
  case 0x0f:
    return std::format("lui r{}, 0x{:04x}", rt, word & 0xffff);
  case 0x20:
    return std::format("lb r{}, {}(r{})", rt, offset, rs);
  case 0x21:
    return std::format("lh r{}, {}(r{})", rt, offset, rs);
  case 0x22:
    return std::format("lwl r{}, {}(r{})", rt, offset, rs);
  case 0x23:
    return std::format("lw r{}, {}(r{})", rt, offset, rs);
  case 0x24:
    return std::format("lbu r{}, {}(r{})", rt, offset, rs);
  case 0x25:
    return std::format("lhu r{}, {}(r{})", rt, offset, rs);
  case 0x26:
    return std::format("lwr r{}, {}(r{})", rt, offset, rs);
  case 0x28:
    return std::format("sb r{}, {}(r{})", rt, offset, rs);
  case 0x29:
    return std::format("sh r{}, {}(r{})", rt, offset, rs);
  case 0x2a:
    return std::format("swl r{}, {}(r{})", rt, offset, rs);
  case 0x2b:
    return std::format("sw r{}, {}(r{})", rt, offset, rs);
  case 0x2e:
    return std::format("swr r{}, {}(r{})", rt, offset, rs);
  case 0x32:
    return std::format("lwc2 r{}, {}(r{})", rt, offset, rs);
  case 0x3a:
    return std::format("swc2 r{}, {}(r{})", rt, offset, rs);
  case 16:
  case 18:
    if (op == 16 && rs >= 16 && (word & 63) == 16) {
      return "rfe";
    }
    if (rs == 0 || rs == 2 || rs == 4 || rs == 6) {
      constexpr const char* kTransfers[] = {"mfc", "cfc", "mtc", "ctc"};
      return std::format("{}{} r{}, {}", kTransfers[rs / 2], op & 3, rt, rd);
    }
    if (rs >= 16) {
      return std::format("cop{} 0x{:07x}", op & 3, word & 0x1ffffff);
    }
    break;
  }
  return std::format(".word 0x{:08x}", word);
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The names are those of Atari's "Software Reference Manual: Tom & Jerry". See README.md.

#include "devices/cpu/jrisc/jrisc_disassembler.h"

#include <format>
#include <string_view>

namespace vitrine::devices {
namespace {

// What stands behind a name.
enum class Shape : std::uint8_t {
  None,
  Target,
  Both,
  Quick,     // 1 to 32
  Bit,       // 0 to 31
  Signed,    // -16 to 15
  LeftShift, // 32 less the count
  Load,
  Store,
  LoadIndex,
  StoreIndex,
  LoadRegister,
  StoreRegister,
  Long,
  Pc,
  Jump,
  Relative,
  Pack,
};
struct Entry {
  std::string_view name;
  Shape shape;
};

constexpr std::array<Entry, 64> kEntries = {{
    {"add", Shape::Both},
    {"addc", Shape::Both},
    {"addq", Shape::Quick},
    {"addqt", Shape::Quick},
    {"sub", Shape::Both},
    {"subc", Shape::Both},
    {"subq", Shape::Quick},
    {"subqt", Shape::Quick},
    {"neg", Shape::Target},
    {"and", Shape::Both},
    {"or", Shape::Both},
    {"xor", Shape::Both},
    {"not", Shape::Target},
    {"btst", Shape::Bit},
    {"bset", Shape::Bit},
    {"bclr", Shape::Bit},
    {"mult", Shape::Both},
    {"imult", Shape::Both},
    {"imultn", Shape::Both},
    {"resmac", Shape::Target},
    {"imacn", Shape::Both},
    {"div", Shape::Both},
    {"abs", Shape::Target},
    {"sh", Shape::Both},
    {"shlq", Shape::LeftShift},
    {"shrq", Shape::Quick},
    {"sha", Shape::Both},
    {"sharq", Shape::Quick},
    {"ror", Shape::Both},
    {"rorq", Shape::Quick},
    {"cmp", Shape::Both},
    {"cmpq", Shape::Signed},
    {"sat8", Shape::Target},
    {"sat16", Shape::Target},
    {"move", Shape::Both},
    {"moveq", Shape::Bit},
    {"moveta", Shape::Both},
    {"movefa", Shape::Both},
    {"movei", Shape::Long},
    {"loadb", Shape::Load},
    {"loadw", Shape::Load},
    {"load", Shape::Load},
    {"loadp", Shape::Load},
    {"load", Shape::LoadIndex},
    {"load", Shape::LoadIndex},
    {"storeb", Shape::Store},
    {"storew", Shape::Store},
    {"store", Shape::Store},
    {"storep", Shape::Store},
    {"store", Shape::StoreIndex},
    {"store", Shape::StoreIndex},
    {"move", Shape::Pc},
    {"jump", Shape::Jump},
    {"jr", Shape::Relative},
    {"mmult", Shape::Both},
    {"mtoi", Shape::Both},
    {"normi", Shape::Both},
    {"nop", Shape::None},
    {"load", Shape::LoadRegister},
    {"load", Shape::LoadRegister},
    {"store", Shape::StoreRegister},
    {"store", Shape::StoreRegister},
    {"sat24", Shape::Target},
    {"pack", Shape::Pack},
}};

Entry entry_of(unsigned code, bool dsp) {
  if (dsp) {
    switch (code) {
    case 32:
      return {"subqmod", Shape::Quick};
    case 33:
      return {"sat16s", Shape::Target};
    case 42:
      return {"sat32s", Shape::Target};
    case 48:
      return {"mirror", Shape::Target};
    case 62:
      return {"illegal", Shape::None};
    case 63:
      return {"addqmod", Shape::Quick};
    default:
      break;
    }
  }
  return kEntries[code];
}

std::string condition_name(unsigned code) {
  switch (code) {
  case 0x00:
    return "";
  case 0x01:
    return "ne,";
  case 0x02:
    return "eq,";
  case 0x04:
    return "cc,";
  case 0x05:
    return "hi,";
  case 0x08:
    return "cs,";
  case 0x14:
    return "pl,";
  case 0x18:
    return "mi,";
  case 0x1F:
    return "never,";
  default:
    return std::format("${:02x},", code);
  }
}

} // namespace

JaguarRiscLine jaguar_risc_disassemble(std::uint32_t address, const std::array<std::uint16_t, 3>& words, bool dsp) {
  const unsigned code = words[0] >> 10U;
  const unsigned source = words[0] >> 5U & 31;
  const unsigned target = words[0] & 31U;
  const unsigned quick = source == 0 ? 32 : source;
  const Entry entry = entry_of(code, dsp);
  const std::string name = entry.shape == Shape::None ? std::string(entry.name) : std::format("{:<8}", entry.name);
  switch (entry.shape) {
  case Shape::None:
    return {name, 2};
  case Shape::Target:
    return {name + std::format("r{}", target), 2};
  case Shape::Both:
    return {name + std::format("r{},r{}", source, target), 2};
  case Shape::Quick:
    return {name + std::format("#{},r{}", quick, target), 2};
  case Shape::Bit:
    return {name + std::format("#{},r{}", source, target), 2};
  case Shape::Signed:
    return {name + std::format("#{},r{}", static_cast<int>(source ^ 16U) - 16, target), 2};
  case Shape::LeftShift:
    return {name + std::format("#{},r{}", 32 - source, target), 2};
  case Shape::Load:
    return {name + std::format("(r{}),r{}", source, target), 2};
  case Shape::Store:
    return {name + std::format("r{},(r{})", target, source), 2};
  case Shape::LoadIndex:
    return {name + std::format("(r{}+{}),r{}", code - 29, quick, target), 2};
  case Shape::StoreIndex:
    return {name + std::format("r{},(r{}+{})", target, code - 35, quick), 2};
  case Shape::LoadRegister:
    return {name + std::format("(r{}+r{}),r{}", code - 44, source, target), 2};
  case Shape::StoreRegister:
    return {name + std::format("r{},(r{}+r{})", target, code - 46, source), 2};
  case Shape::Long:
    return {name + std::format("#${:08x},r{}", static_cast<std::uint32_t>(words[2]) << 16 | words[1], target), 6};
  case Shape::Pc:
    return {name + std::format("pc,r{}", target), 2};
  case Shape::Jump:
    return {name + condition_name(target) + std::format("(r{})", source), 2};
  case Shape::Relative:
    return {name + condition_name(target) +
                std::format("${:06x}", (address + 2 + ((source ^ 16U) - 16U) * 2) & 0xFFFFFF),
            2};
  case Shape::Pack:
    return {std::format("{:<8}r{}", source == 0 ? "pack" : "unpack", target), 2};
  }
  return {name, 2};
}

} // namespace vitrine::devices

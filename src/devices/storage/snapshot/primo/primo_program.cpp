// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Both layouts are documented by MAME's Primo driver (src/mame/microkey/primo_m.cpp, BSD-3-Clause, Krzysztof
// Strzecha).

#include "devices/storage/snapshot/primo/primo_program.h"

#include <cstddef>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::string_view kSnapshotMark = "PS01";
constexpr std::size_t kSnapshotHeader = 38;
constexpr std::size_t kSnapshotMemory = 0xC000;
constexpr std::uint16_t kSnapshotBase = 0x4000;
constexpr std::size_t kProgramHeader = 4;

} // namespace

PrimoProgram read_primo_program(std::span<const std::uint8_t> image) {
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(image[at] | (image[at + 1] << 8)); };
  PrimoProgram program;
  bool marked = image.size() > kSnapshotMark.size();
  for (std::size_t index = 0; marked && index < kSnapshotMark.size(); ++index) {
    marked = image[index] == static_cast<std::uint8_t>(kSnapshotMark[index]);
  }
  if (marked) {
    if (image.size() < kSnapshotHeader + kSnapshotMemory) {
      throw std::runtime_error("The Primo snapshot (.pss) is cut short");
    }
    PrimoRegisters& registers = program.snapshot.emplace();
    for (std::size_t pair = 0; pair < registers.main.size(); ++pair) {
      registers.main[pair] = word(4 + 2 * pair);
      registers.shadow[pair] = word(12 + 2 * pair);
    }
    registers.pc = word(20);
    registers.sp = word(22);
    registers.i = image[24];
    registers.r = image[25];
    registers.ix = word(26);
    registers.iy = word(28);
    registers.port = image[30];
    program.load = kSnapshotBase;
    program.start = registers.pc;
    program.data.assign(image.begin() + kSnapshotHeader, image.begin() + kSnapshotHeader + kSnapshotMemory);
    return program;
  }
  if (image.size() <= kProgramHeader) {
    throw std::runtime_error("Not a Primo program (.pp)");
  }
  program.load = word(0);
  program.start = word(2);
  program.data.assign(image.begin() + kProgramHeader, image.end());
  if (program.load < kSnapshotBase || program.load + program.data.size() > 0x10000) {
    throw std::runtime_error("Not a Primo program (.pp): it does not fit the memory");
  }
  return program;
}

} // namespace vitrine::devices

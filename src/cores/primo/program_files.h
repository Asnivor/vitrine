// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::primo {

// The CPU and the output port as a snapshot holds them. The register pairs are high byte first in value.
struct SnapshotRegisters {
  std::array<std::uint16_t, 4> main{};   // BC, DE, HL, AF
  std::array<std::uint16_t, 4> shadow{}; // the same of the other set
  std::uint16_t pc = 0;
  std::uint16_t sp = 0;
  std::uint8_t i = 0;
  std::uint8_t r = 0;
  std::uint16_t ix = 0;
  std::uint16_t iy = 0;
  std::uint8_t port = 0;
};

// Something that goes straight into memory: a program that is then started, or a snapshot of the whole machine.
struct Program {
  std::uint16_t load = 0;
  std::uint16_t start = 0;
  std::vector<std::uint8_t> data;
  std::optional<SnapshotRegisters> snapshot;
};

// Reads the emulators' .pss (a snapshot, "PS01") and .pp (a program: where it goes, where it starts, its bytes).
// Throws std::runtime_error.
[[nodiscard]] Program read_program(std::span<const std::uint8_t> image);

} // namespace vitrine::cores::primo

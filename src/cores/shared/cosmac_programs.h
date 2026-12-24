// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/program/cosmac/cosmac_program.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {

// The program put into a small CDP1802 machine's memory, with the interpreter it needs. On the real machine both were
// typed in or loaded from tape first; here a file goes in as a medium, stays through a power cycle, and a reset runs
// it.
class CosmacPrograms {
public:
  // The interpreter for a kind of program, from the machine's firmware.
  void set_interpreter(devices::CosmacProgramKind kind, std::vector<devices::CosmacBlock> blocks);

  // Throws std::runtime_error for a file that can't be read, needs an interpreter that isn't here, or doesn't fit in
  // `memory` bytes.
  void check(std::span<const std::uint8_t> image, const std::string& name, std::size_t memory) const;
  // Takes a file that check() passed; an empty image takes the program out.
  void insert(std::span<const std::uint8_t> image, const std::string& name);

  [[nodiscard]] bool loaded() const { return !program_.blocks.empty(); }
  [[nodiscard]] devices::CosmacProgramKind kind() const { return program_.kind; }
  // Puts the program and its interpreter where they go.
  void write_to(std::span<std::uint8_t> memory) const;

private:
  struct Interpreter {
    devices::CosmacProgramKind kind;
    std::vector<devices::CosmacBlock> blocks;
  };
  [[nodiscard]] const Interpreter* interpreter(devices::CosmacProgramKind kind) const;

  std::vector<Interpreter> interpreters_;
  devices::CosmacProgram program_;
};

} // namespace vitrine::cores

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/cosmac_programs.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {

using devices::CosmacBlock;
using devices::CosmacProgramKind;

void CosmacPrograms::set_interpreter(CosmacProgramKind kind, std::vector<CosmacBlock> blocks) {
  interpreters_.push_back({kind, std::move(blocks)});
}

const CosmacPrograms::Interpreter* CosmacPrograms::interpreter(CosmacProgramKind kind) const {
  const auto found =
      std::find_if(interpreters_.begin(), interpreters_.end(), [&](const Interpreter& at) { return at.kind == kind; });
  return found == interpreters_.end() ? nullptr : &*found;
}

void CosmacPrograms::check(std::span<const std::uint8_t> image, const std::string& name, std::size_t memory) const {
  const auto program = devices::read_cosmac_program(image, name);
  const Interpreter* needed = interpreter(program.kind);
  if (program.kind != CosmacProgramKind::MachineCode && needed == nullptr) {
    throw std::runtime_error(program.kind == CosmacProgramKind::Chip8X
                                 ? "This is a CHIP-8X program, and this machine has no CHIP-8X interpreter: see the "
                                   "firmware manager."
                                 : "This is a CHIP-8 program, and the CHIP-8 interpreter isn't here: see the firmware "
                                   "manager.");
  }
  std::size_t end = program.end();
  if (needed != nullptr) {
    end = std::max(end, devices::CosmacProgram{needed->kind, needed->blocks}.end());
  }
  if (end > memory) {
    constexpr std::size_t kKilobyte = 1024;
    throw std::runtime_error("This program needs " + std::to_string((end + kKilobyte - 1) / kKilobyte) +
                             "K of memory: choose more in the machine's settings.");
  }
}

void CosmacPrograms::insert(std::span<const std::uint8_t> image, const std::string& name) {
  program_ = image.empty() ? devices::CosmacProgram{} : devices::read_cosmac_program(image, name);
}

void CosmacPrograms::write_to(std::span<std::uint8_t> memory) const {
  if (!loaded()) {
    return;
  }
  const auto write = [&](const std::vector<CosmacBlock>& blocks) {
    for (const CosmacBlock& block : blocks) {
      if (block.address >= memory.size()) {
        continue;
      }
      const std::size_t room = memory.size() - block.address;
      std::copy_n(block.data.begin(), std::min(room, block.data.size()), memory.begin() + block.address);
    }
  };
  if (const Interpreter* needed = interpreter(program_.kind); needed != nullptr) {
    write(needed->blocks);
  }
  write(program_.blocks);
}

} // namespace vitrine::cores

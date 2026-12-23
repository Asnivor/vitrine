// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/fmtowns/board.h"
#include "emu/services.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::fmtowns {

// What a debugger wants to hear about. Empty functions cost nothing.
struct ProcessorHooks {
  std::function<void(std::uint64_t)> exec;
  std::function<void(const emu::ExecHooks::Step&)> step;
  std::function<void(const emu::TraceLine&)> trace;
  [[nodiscard]] bool any() const { return exec || step || trace; }
};

// The processor with its connection to the board. The core calls it once a frame.
class ProcessorUnit : public ProcessorHost {
public:
  virtual void power_on() = 0;
  virtual void reset() = 0;
  // Until the board says that the frame is over.
  virtual void run(const ProcessorHooks& hooks) = 0;
  [[nodiscard]] virtual std::uint64_t cycles() const = 0;
  virtual void sync_state(emu::StateArchive& archive) = 0;

  [[nodiscard]] virtual std::string name() const = 0;
  [[nodiscard]] virtual std::vector<emu::RegisterValue> registers() const = 0;
  virtual bool set_register(std::string_view name, std::uint64_t value) = 0;
  // At a linear address.
  [[nodiscard]] virtual emu::Disassembly disassemble(std::uint32_t address) = 0;
};

[[nodiscard]] std::unique_ptr<ProcessorUnit> make_processor(Board& board);

} // namespace vitrine::cores::fmtowns

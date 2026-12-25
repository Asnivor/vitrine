// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::octopus {

// The Octopus's keyboard: 109 keys, of which it sends the number of each that goes down, and the number with bit 7 set
// as it comes up. What a key means is the ROM's business, and so is its repeating.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // True when Ctrl, Shift and Del have gone down together, which holds the line low until the machine resets.
  bool sample(const emu::InputFrame& input);

  [[nodiscard]] bool waiting() const { return sent_ != queued_; }
  std::uint8_t take();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 16;

  void queue(std::uint8_t code);

  MatrixKeyboard matrix_;
  std::size_t control_;
  std::size_t left_shift_;
  std::size_t right_shift_;
  std::size_t delete_;
  std::array<std::uint8_t, kLines> down_{}; // as they were last sent
  std::array<std::uint8_t, 256> codes_{};
  std::uint8_t sent_ = 0;
  std::uint8_t queued_ = 0;
  bool reset_down_ = false;
};

} // namespace vitrine::cores::octopus

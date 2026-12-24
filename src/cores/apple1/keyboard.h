// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::apple1 {

// An ASCII keyboard of 1976 on the Apple 1's keyboard socket: seven data lines, a strobe, and the RESET and CLEAR
// SCREEN keys, which are wired to the board and not to the encoder.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);
  // The code of a key that went down this frame.
  [[nodiscard]] std::optional<std::uint8_t> struck() const { return struck_; }
  [[nodiscard]] bool reset_down() const { return matrix_.pressed(reset_); }
  [[nodiscard]] bool clear_down() const { return matrix_.pressed(clear_); }

  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kLines = 8;

  MatrixKeyboard matrix_;
  std::size_t shift_;
  std::size_t control_;
  std::size_t reset_;
  std::size_t clear_;
  std::array<std::uint32_t, kLines> held_{};
  std::optional<std::uint8_t> struck_;
};

} // namespace vitrine::cores::apple1

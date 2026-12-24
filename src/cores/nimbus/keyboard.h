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

namespace vitrine::cores::nimbus {

// The Nimbus's keyboard, a processor of its own that sends a byte on a serial line for each key pressed, and the same
// with the top bit set when it is let go. The numbers are those of IBM's first keyboard, and so is the layout.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // The keys as the frame has them: what has changed joins the queue.
  void sample(const emu::InputFrame& input);
  [[nodiscard]] bool waiting() const { return count_ > 0; }
  [[nodiscard]] std::uint8_t take();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 11;
  static constexpr std::size_t kQueue = 64;

  void send(std::uint8_t code);

  MatrixKeyboard matrix_;
  std::array<std::uint8_t, kLines> down_{};
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t first_ = 0;
  std::uint8_t count_ = 0;
};

} // namespace vitrine::cores::nimbus

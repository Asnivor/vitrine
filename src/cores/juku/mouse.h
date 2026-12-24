// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::juku {

// The E4701, the mouse made for the Juku. It interrupts on each step it moves and each change of a button, and its port
// says which way the step went.
class Mouse {
public:
  explicit Mouse(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);
  // One step of the ball at most: whether there is something to read.
  [[nodiscard]] bool pending() const;
  [[nodiscard]] std::uint8_t read();
  void reset();

  void sync_state(emu::StateArchive& archive);
  static void add_bindings(std::map<std::string, std::string>& bindings);

private:
  std::size_t left_button_ = 0;
  std::size_t right_button_ = 0;
  std::size_t horizontal_axis_ = 0;
  std::size_t vertical_axis_ = 0;
  int horizontal_ = 0; // steps not yet read
  int vertical_ = 0;
  std::uint8_t buttons_ = 0;
  std::uint8_t buttons_read_ = 0;
};

} // namespace vitrine::cores::juku

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/io/lk201/lk201.h"

#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::rainbow {

// The LK201's keys, each at the code that it sends: line and bit are the code's upper five bits and lower three.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);
  [[nodiscard]] devices::Lk201& device() { return device_; }
  [[nodiscard]] const devices::Lk201& device() const { return device_; }
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
  devices::Lk201 device_;
};

} // namespace vitrine::cores::rainbow

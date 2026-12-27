// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::psion3 {

enum class KeyboardKind : std::uint8_t {
  Series3,
  Series3s,
  PocketBook,
  Series3a,
  Series3c,
  PocketBook2,
  Siena,
  Workabout,
  WorkaboutMx,
  Handheld,
  Laptop
};

// A machine's keys: up to ten columns of up to eleven contacts, and one key to switch on with that has a line of its
// own.
class Keyboard {
public:
  static constexpr int kColumns = 10;

  Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind);

  void sample(const emu::InputFrame& input) { keys_.sample(input); }

  [[nodiscard]] unsigned column(int index) const { return keys_.line(static_cast<std::size_t>(index)); }
  [[nodiscard]] bool on() const { return keys_.pressed(on_); }
  // A key that wakes the later machines: ESC or an application's button.
  [[nodiscard]] bool wakes() const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  // Every machine's together: a key has the same name on them all.
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard keys_;
  std::size_t on_;
};

} // namespace vitrine::cores::psion3

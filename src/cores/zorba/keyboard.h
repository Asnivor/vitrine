// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::zorba {

// The Zorba's keyboard: a microcontroller that turns its 95 keys into codes and sends them at 1200 baud. A key that is
// held repeats. The function, cursor and pad keys have codes from 80 hex, which the BIOS turns into what the user
// chose.
class Keyboard {
public:
  [[nodiscard]] static const std::vector<MatrixRow>& rows();
  [[nodiscard]] static std::map<std::string, std::string> bindings() { return MatrixKeyboard::bindings(rows()); }

  Keyboard(emu::ControllerDefinition& controller, std::int64_t cpu_hz);

  void reset();
  // Once a frame.
  void sample(const emu::InputFrame& input, std::int64_t now);
  // The next character, once the line is free.
  std::optional<std::uint8_t> take(std::int64_t now);

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] std::vector<std::string> lit() const;

  void sync_state(emu::StateArchive& archive);

private:
  void send(std::size_t key);

  MatrixKeyboard keys_;
  std::int64_t cpu_hz_;
  std::vector<std::size_t> indexes_; // of the keys that send a code, in the table's order
  std::vector<std::uint8_t> held_;   // of them, as they were in the last frame
  std::size_t shift_;
  std::size_t control_;
  std::size_t caps_lock_;
  std::size_t shift_lock_;
  std::array<std::uint8_t, 16> queue_{};
  std::int32_t waiting_ = 0;
  bool caps_ = false;
  bool shifted_ = false; // the shift lock
  bool caps_held_ = false;
  bool shift_held_ = false;
  std::int32_t repeating_ = -1; // the key pressed last, while it is down
  std::int64_t repeat_at_ = 0;
  std::int64_t free_at_ = 0;
};

} // namespace vitrine::cores::zorba

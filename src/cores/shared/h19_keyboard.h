// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/terminal/h19/h19.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores {

// The H19's keyboard, which the H88 and H89 have built in. OFF LINE and CAPS LOCK latch.
class H19Keyboard {
public:
  explicit H19Keyboard(emu::ControllerDefinition& controller);

  // Once a frame: what the keys do to the terminal.
  void sample(const emu::InputFrame& input, devices::H19Terminal& terminal);
  // RESET with the right-hand SHIFT.
  [[nodiscard]] bool reset() const { return reset_; }
  // CAPS LOCK as a machine's owner leaves it: a monitor that knows only capitals wants it down.
  void set_caps_lock(bool down) { caps_lock_ = down; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] std::vector<std::string> lit() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 4;

  MatrixKeyboard keys_;
  std::size_t shift_;
  std::size_t right_shift_;
  std::size_t control_;
  std::size_t repeat_;
  std::size_t break_;
  std::size_t reset_key_;
  std::size_t off_line_key_;
  std::size_t caps_lock_key_;
  std::array<std::uint32_t, kLines> held_{};
  std::array<std::uint32_t, kLines> waiting_{}; // pressed, and not sent yet
  int last_key_ = -1;
  bool off_line_held_ = false;
  bool caps_lock_held_ = false;
  bool off_line_ = false;
  bool caps_lock_ = false;
  bool reset_ = false;
};

} // namespace vitrine::cores

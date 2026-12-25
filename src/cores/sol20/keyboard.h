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
#include <string>
#include <vector>

namespace vitrine::cores::sol20 {

// The Sol-20's keyboard: an encoder that sends a character and a strobe for each key pressed, with three keys that
// latch and light, and a REPEAT key. The port holds the character until the program reads it.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  // Once a frame.
  void sample(const emu::InputFrame& input);
  void power_on(bool upper_case);

  [[nodiscard]] bool ready() const { return ready_; }
  std::uint8_t read() {
    ready_ = false;
    return code_;
  }

  // REPEAT and UPPER CASE together restart the machine.
  [[nodiscard]] bool restart() const { return restart_; }
  // LOCAL is lit: the serial port hears itself.
  [[nodiscard]] bool local() const { return local_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] std::vector<std::string> lit() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 3;

  void send(std::size_t key);

  MatrixKeyboard keys_;
  std::size_t shift_;
  std::size_t control_;
  std::size_t shift_lock_key_;
  std::size_t upper_case_key_;
  std::size_t local_key_;
  std::size_t repeat_key_;
  std::array<std::uint32_t, kLines> held_{};
  std::array<std::uint32_t, kLines> waiting_{}; // pressed, and not sent yet
  std::array<bool, 3> latches_held_{};
  int last_key_ = -1; // for REPEAT
  int repeat_wait_ = 0;
  bool shift_lock_ = false;
  bool upper_case_ = false;
  bool local_ = false;
  bool restart_ = false;
  bool ready_ = false;
  std::uint8_t code_ = 0;
};

} // namespace vitrine::cores::sol20

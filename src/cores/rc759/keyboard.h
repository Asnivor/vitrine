// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::rc759 {

// The RC739 keyboard: 98 keys, each with a number that it sends when it goes down, and again with the top bit set when
// it comes up. Its processor isn't dumped, so what it does is as the user's guide and the self-test's manual say.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);
  Keyboard(const Keyboard&) = delete;
  Keyboard& operator=(const Keyboard&) = delete;

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  // The computer switches its power.
  void set_power(bool on, std::int64_t now);
  // Up to a time in the CPU's clocks; a byte for the computer once it has taken the last one.
  void run_to(std::int64_t now);

  [[nodiscard]] bool ready() const { return ready_; }
  std::uint8_t read() {
    ready_ = false;
    return data_;
  }
  // How often it has clicked since the last call.
  int take_clicks();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 7;
  static constexpr std::size_t kQueue = 32;

  void send(std::uint8_t code);
  void scan(std::int64_t now);

  MatrixKeyboard matrix_;
  std::array<std::uint32_t, kLines> down_{};
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t queued_ = 0;
  std::uint8_t data_ = 0;
  bool ready_ = false;
  bool on_ = false;
  bool tested_ = false;
  bool clicks_on_ = true;
  std::uint8_t clicks_ = 0;
  int repeating_ = -1;
  int repeats_ = 0;
  std::int64_t repeat_at_ = 0;
  std::int64_t power_at_ = 0;
  std::int64_t next_scan_ = 0;
  std::int64_t next_send_ = 0;
};

} // namespace vitrine::cores::rc759

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/io/msm58321/msm58321.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::apricot {

// The infra-red keyboard of the Apricot F1, F2 and F10. It has no wire to hear by, so it says everything itself: it
// repeats its keys, and has a key that sends the date and time. A message is three numbers of four bits (the shifts,
// then the key's place in its matrix, low half first), each sent as a byte that shows a damaged bit.
//
// The codes were read from the F1's ROM, version 1.6.
class F1Keyboard {
public:
  explicit F1Keyboard(emu::ControllerDefinition& controller);

  void power_on();
  void sample(const emu::InputFrame& input);
  void run_clock_to(std::int64_t crystal_clocks) { clock_.run_to(crystal_clocks); }

  [[nodiscard]] bool waiting() const { return count_ > 0; }
  [[nodiscard]] std::uint8_t take();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 13;
  static constexpr std::size_t kQueue = 128;

  void send(int shifts, int code);
  void send_time();

  MatrixKeyboard matrix_;
  std::size_t time_;
  devices::Msm58321 clock_;

  std::array<std::uint8_t, kLines> down_{};
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t first_ = 0;
  std::uint8_t count_ = 0;
  std::uint8_t held_ = 0;  // the key that repeats, or 0
  std::uint16_t wait_ = 0; // frames until it does
  bool time_down_ = false;
};

} // namespace vitrine::cores::apricot

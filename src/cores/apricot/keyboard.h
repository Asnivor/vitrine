// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/devices/bus/apricot/keyboard/hle.cpp (the key numbers and the commands)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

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

// The keys as they lie, with the numbers they send.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

// The Apricot's keyboard: a processor of its own on a serial line, which sends a byte for each key pressed and the same
// with the top bit set when it is let go. The machine's clock is in it, with the battery, and the mouse plugs into it.
// Its display of two lines of 40 characters isn't shown.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void power_on();
  void reset();
  // The keys and the mouse as the frame has them: what has changed joins the queue.
  void sample(const emu::InputFrame& input);
  void run_clock_to(std::int64_t crystal_clocks) { clock_.run_to(crystal_clocks); }

  // The serial line: a byte from the machine, and the next one for it.
  void receive(std::uint8_t value);
  [[nodiscard]] bool waiting() const { return count_ > 0; }
  [[nodiscard]] std::uint8_t take();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 13;
  static constexpr std::size_t kQueue = 128;

  void send(int value);
  void sample_mouse(const emu::InputFrame& input);

  MatrixKeyboard matrix_;
  std::size_t mouse_left_;
  std::size_t mouse_right_;
  std::size_t mouse_x_;
  std::size_t mouse_y_;
  devices::Msm58321 clock_; // OKI's MSM5832 has the same registers

  std::array<std::uint8_t, kLines> down_{};
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t first_ = 0;
  std::uint8_t count_ = 0;
  int clock_digit_ = -1; // which one the machine sets next, or -1
  bool mouse_on_ = false;
  std::uint8_t mouse_buttons_ = 0;
};

} // namespace vitrine::cores::apricot

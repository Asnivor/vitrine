// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/sms_ctrl/ (the paddle's halves, the Sports Pad's counters), and
// sportsjp.cpp (the Japanese Sports Pad's timed read), copyright-holders Fabio Priuli, Enik Land

#pragma once

#include "cores/sms/cartridge.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::cores::sms {

// One controller port and whatever is in it. The controls are the same for every device, so that one can take another's
// place when a game that needs it goes in.
class Port {
public:
  static constexpr std::int32_t kAimMost = 1023; // of the gun's axes, over the whole picture

  // The six lines as they are read, and the seventh.
  static constexpr std::uint8_t kUp = 0x01;
  static constexpr std::uint8_t kDown = 0x02;
  static constexpr std::uint8_t kLeft = 0x04;
  static constexpr std::uint8_t kRight = 0x08;
  static constexpr std::uint8_t kFirst = 0x10;  // TL: the first button
  static constexpr std::uint8_t kSecond = 0x20; // TR: the second

  // `pads_only`: nothing with an axis goes into it.
  Port(emu::ControllerDefinition& controller, int player, bool pads_only);

  void plug(PortDevice device) { device_ = device; }
  [[nodiscard]] PortDevice device() const { return device_; }
  void reset();
  // At a frame's start.
  void sample(const emu::InputFrame& input);

  // The six lines, low for what is pressed, at a time in the processor's clocks.
  [[nodiscard]] std::uint8_t lines(std::int64_t clock) const;
  // The console drives TH, or lets it float, which leaves it high.
  void set_th(bool high, std::int64_t clock);

  [[nodiscard]] bool pressed(std::uint8_t line) const { return (held_ & line) != 0; }
  [[nodiscard]] int aim_x() const { return static_cast<int>(aim_x_); }
  [[nodiscard]] int aim_y() const { return static_cast<int>(aim_y_); }

  void sync_state(emu::StateArchive& archive);

private:
  std::array<std::size_t, 6> buttons_{};
  bool axes_ = false;
  std::size_t gun_x_ = 0;
  std::size_t gun_y_ = 0;
  std::size_t paddle_ = 0;

  PortDevice device_ = PortDevice::Pad;
  std::uint8_t held_ = 0; // the pad's six
  std::int32_t aim_x_ = 0;
  std::int32_t aim_y_ = 0;
  std::int32_t paddle_axis_ = 0;
  std::int32_t paddle_place_ = 0;

  // ---- the Sports Pad ----
  std::array<std::uint8_t, 2> ball_{};    // how far it has been rolled
  std::array<std::uint8_t, 2> counted_{}; // and up to where the console knows
  std::array<std::uint8_t, 2> read_{};
  std::uint8_t ball_lines_ = 0x0F;
  std::uint8_t ball_axis_ = 0;
  bool th_ = true;
  std::int64_t th_rose_ = 0;
};

} // namespace vitrine::cores::sms

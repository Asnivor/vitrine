// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::ibmpc {

// A Microsoft serial mouse with two buttons: at 1200 baud, three characters of seven bits whenever it has moved or a
// button has changed, and an "M" when the computer gives it power through RTS.
class SerialMouse {
public:
  static constexpr int kDivisor = 96; // the serial port's, for 1200 baud

  // `pause` is a wait after each three characters, for a driver that loses them when they come without one.
  explicit SerialMouse(emu::ControllerDefinition& controller, std::int64_t pause = 0);

  void update(const emu::InputFrame& input);
  void set_power(bool on, std::int64_t time);
  // A character that has arrived by now, or -1.
  int send(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] bool has_news() const { return x_ != 0 || y_ != 0 || buttons_ != reported_; }

  std::int64_t pause_;
  std::size_t left_;
  std::size_t right_;
  std::size_t axis_x_;
  std::size_t axis_y_;
  int x_ = 0;
  int y_ = 0;
  int buttons_ = 0;
  int reported_ = 0;
  bool powered_ = false;
  std::array<std::uint8_t, 3> packet_{};
  int left_to_send_ = 0;
  std::int64_t next_event_ = kNever;
};

} // namespace vitrine::cores::ibmpc

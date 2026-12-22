// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::x68000 {

// The keyboard's own controller at the level of its serial link: scan codes up at 2,400 baud, commands down (Inside
// X68000 pp. 356-362). Time is 200 MHz ticks.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset(std::int64_t time);
  void update(const emu::InputFrame& input);
  // The next scan code, if one is due and the computer will take it; otherwise -1. Call it at next_event().
  int send(std::int64_t time, bool allowed);
  void command(std::uint8_t value, std::int64_t time);
  // MSCTRL for a mouse plugged into the keyboard.
  [[nodiscard]] bool mouse_control() const { return mouse_control_; }
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> keyboard_layout() const override;
  emu::KeyboardStyle keyboard_style() const override { return {"x68000"}; }
  std::vector<std::string> lit_keys() const override;

private:
  static constexpr int kQueueSize = 64;

  void push(std::uint8_t code);

  std::array<std::size_t, 128> buttons_{};
  std::array<bool, 128> down_{};
  std::array<std::uint8_t, kQueueSize> queue_{};
  int queue_head_ = 0;
  int queue_count_ = 0;
  int repeating_ = -1;
  std::int64_t repeat_time_ = 0;
  std::int64_t next_event_ = 0;
  int repeat_delay_ms_ = 500;
  int repeat_period_ms_ = 110;
  std::uint8_t lamps_ = 0x7F; // 0 is lit
  bool enabled_ = true;
  bool mouse_control_ = true;
};

// The mouse: three bytes at 4,800 baud each time MSCTRL falls.
class Mouse {
public:
  explicit Mouse(emu::ControllerDefinition& controller);

  void reset();
  void update(const emu::InputFrame& input);
  // The MSCTRL line.
  void set_control(bool high, std::int64_t time);
  // The byte due at next_event(), or -1.
  int send(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  void sync_state(emu::StateArchive& archive);

private:
  std::array<std::size_t, 2> buttons_{};
  std::array<std::size_t, 2> axes_{};
  std::array<std::uint8_t, 3> packet_{};
  int packet_left_ = 0;
  int x_ = 0;
  int y_ = 0;
  std::uint8_t pressed_ = 0;
  bool control_ = true;
  std::int64_t next_event_ = INT64_MAX;
};

} // namespace vitrine::cores::x68000

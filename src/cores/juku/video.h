// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8253/i8253.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::juku {

// The picture: dots out of the memory from &D800 on, a whole character (8 dots, 1 us) at a time. Two 8253s make every
// one of its times, so a program may choose its size: how long a line and a frame are, how much of each is dark, and
// where in the dark the monitor's pulses come.
class Video {
public:
  static constexpr int kLineCharacters = 64; // which the ROM sets, and the monitor needs
  static constexpr int kLines = 313;

  Video();

  void power_on();
  // The timers, lines: ports &10 to &13; frame: &14 to &17.
  [[nodiscard]] devices::I8253& line_timer() { return line_timer_; }
  [[nodiscard]] devices::I8253& frame_timer() { return frame_timer_; }

  // The next line, out of the memory from &D800 on.
  void run_line(std::span<const std::uint8_t> memory);
  // Low in the dark between two pictures: its end interrupts.
  [[nodiscard]] bool picture_output() const { return frame_timer_.output(1); }

  void render();
  [[nodiscard]] emu::VideoView view() const;

  void sync_state(emu::StateArchive& archive);

private:
  // What a monitor shows: 52 us and 288 lines.
  static constexpr int kVisibleCharacters = 52;
  static constexpr int kVisibleLines = 288;
  using Picture = std::array<std::uint8_t, static_cast<std::size_t>(kVisibleCharacters) * kVisibleLines>;

  devices::I8253 line_timer_;
  devices::I8253 frame_timer_;
  std::uint32_t address_ = 0;
  int lines_after_sync_ = 0;
  Picture drawn_{};
  Picture shown_{};
  std::vector<std::uint32_t> framebuffer_;
};

} // namespace vitrine::cores::juku

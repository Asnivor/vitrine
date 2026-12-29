// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/next/specnext_copper.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace vitrine::cores::specnext {

// The Next's copper: a list of 1024 instructions of 16 bits, run at 28 MHz.
//
//   0 rrrrrrr vvvvvvvv   MOVE: value v into register r; r = 0 does nothing
//   1 hhhhhh  vvvvvvvvv  WAIT: until the beam is on line v and at or past column h, in units of 8 pixels
//
// The machine tells it where the beam is and carries out its MOVEs.
class Copper {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr std::size_t kInstructions = 1024;

  // Register &62's modes.
  static constexpr int kStop = 0;
  static constexpr int kFromStart = 1;
  static constexpr int kResume = 2;
  static constexpr int kEveryFrame = 3; // from its start at the top of every frame

  void reset() {
    mode_ = kStop;
    next_ = 0;
    due_ = kNever;
  }

  void set_mode(int mode, std::int64_t now) {
    if (mode == mode_) {
      return;
    }
    mode_ = mode;
    due_ = kNever;
    if (mode == kFromStart || mode == kEveryFrame) {
      next_ = 0;
    }
    if (mode == kFromStart || mode == kResume) {
      due_ = now;
    }
  }
  [[nodiscard]] int mode() const { return mode_; }

  // The beam is at the first of the picture's lines.
  void start_frame(std::int64_t now) {
    if (mode_ == kEveryFrame) {
      next_ = 0;
      due_ = now;
    }
  }

  void write_list(std::size_t address, std::uint8_t value) { list_[address % list_.size()] = value; }

  // When the next instruction runs.
  [[nodiscard]] std::int64_t due() const { return due_; }

  // Runs the instructions due by `now`. `wait(line, column, at)` gives the time from `at` when the beam is there, or
  // kNever; `move(number, value, at)` writes a register, which may be the copper's own.
  template <class Wait, class Move>
  void run_to(std::int64_t now, const Wait& wait, const Move& move) {
    while (due_ <= now) {
      const std::int64_t at = due_;
      const int high = list_[next_ * 2u];
      const int low = list_[next_ * 2u + 1];
      if ((high & 0x80) != 0) {
        const std::int64_t there = wait(((high & 1) << 8) | low, ((high >> 1) & 0x3F) * 8, at);
        if (there > at) {
          due_ = there; // it looks again then
          return;
        }
        advance();
        due_ = at + 1;
        continue;
      }
      advance();
      if (high == 0) {
        due_ = at + 1;
      } else {
        due_ = at + 2;
        move(static_cast<std::uint8_t>(high), static_cast<std::uint8_t>(low), at);
      }
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("copper", 1, [&] {
      archive.sync_array("list", std::span(list_));
      archive.sync("mode", mode_);
      archive.sync("next", next_);
      archive.sync("due", due_);
    });
  }

private:
  void advance() { next_ = static_cast<std::uint16_t>((next_ + 1) % kInstructions); }

  std::array<std::uint8_t, kInstructions * 2> list_{};
  int mode_ = kStop;
  std::uint16_t next_ = 0;
  std::int64_t due_ = kNever;
};

} // namespace vitrine::cores::specnext

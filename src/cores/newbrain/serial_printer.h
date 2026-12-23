// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::newbrain {

// A printer on the serial socket. The ROM makes the characters bit by bit, so this listens to the line as a printer
// does: from the edge that starts one, a look at the middle of each bit. Output only, and so not part of the state.
class SerialPrinter {
public:
  void set_bit_length(int clocks) { bit_length_ = clocks; }
  void restart() { receiving_ = false; }

  // The line has changed to `high` at `now`.
  void line(bool high, std::int64_t now) {
    catch_up(now);
    if (high_ && !high && !receiving_) {
      receiving_ = true;
      bits_ = 0;
      value_ = 0;
      next_look_ = now + bit_length_ + bit_length_ / 2;
    }
    high_ = high;
  }
  void catch_up(std::int64_t now) {
    while (receiving_ && next_look_ <= now) {
      if (bits_ < kBits) {
        value_ |= (high_ ? 1 : 0) << bits_;
        ++bits_;
        next_look_ += bit_length_;
      } else {
        receiving_ = false;
        if (high_ && count_ < printed_.size()) { // a low stop bit: it was no character
          printed_[count_] = static_cast<std::uint8_t>(value_);
          ++count_;
        }
      }
    }
  }

  void begin_frame() { count_ = 0; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const { return std::span(printed_).first(count_); }

private:
  static constexpr int kBits = 8;

  int bit_length_ = 1;
  bool high_ = false;
  bool receiving_ = false;
  int bits_ = 0;
  int value_ = 0;
  std::int64_t next_look_ = 0;
  std::array<std::uint8_t, 256> printed_{}; // in this frame
  std::size_t count_ = 0;
};

} // namespace vitrine::cores::newbrain

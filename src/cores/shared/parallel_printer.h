// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores {

// A printer on a parallel port, always ready. The machine puts a byte on data() and pulses the strobe; what was printed
// goes to the host each frame.
class ParallelPrinter final : public emu::Printer {
public:
  ParallelPrinter() { printed_.reserve(kRoom); }

  void begin_frame() { printed_.clear(); }
  void data(std::uint8_t value) { data_ = value; }
  void print(std::uint8_t value) {
    if (printed_.size() < kRoom) {
      printed_.push_back(value);
    }
  }
  // The byte is taken as the strobe becomes active.
  void strobe(bool active) {
    if (active && !strobe_ && printed_.size() < kRoom) {
      printed_.push_back(data_);
    }
    strobe_ = active;
  }

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  template <class Archive>
  void sync_state(Archive& archive) {
    archive.section("printer", 1, [&] {
      archive.sync("data", data_);
      archive.sync("strobe", strobe_);
    });
  }

private:
  static constexpr std::size_t kRoom = 4096; // more than any of the machines can send in a frame

  std::vector<std::uint8_t> printed_;
  std::uint8_t data_ = 0;
  bool strobe_ = false;
};

} // namespace vitrine::cores

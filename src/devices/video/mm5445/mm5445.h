// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/video/mm5445.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A plain class.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// National's MM5445, a driver for fluorescent displays: 33 outputs behind a shift register. A 1 begins a message, and
// the 35th clock after it puts what came in between on the outputs.
class Mm5445 {
public:
  static constexpr int kOutputs = 33;

  void power_on() { *this = {}; }
  void set_data(bool high) { data_ = high; }
  void set_enable(bool high) { off_ = high; } // the pin is active low
  // True when this puts a new message on the outputs.
  bool set_clock(bool high) {
    constexpr int kMessage = 35;
    constexpr std::uint64_t kFirst = std::uint64_t{1} << 34;
    const bool rises = high && !clock_;
    clock_ = high;
    if (!rises)
      return false;
    const std::uint64_t in = data_ && !off_ ? kFirst : 0;
    const bool begins = in != 0 && (shifted_ & kFirst) == 0;
    shifted_ = (shifted_ & (kFirst - 1)) | in;
    if (count_ == 0 && !begins)
      return false;
    if (count_ == kMessage) {
      count_ = 0;
      outputs_ = shifted_ & ((std::uint64_t{1} << kOutputs) - 1);
      return true;
    }
    shifted_ >>= 1;
    ++count_;
    return false;
  }
  // O1 is bit 0.
  [[nodiscard]] std::uint64_t outputs() const { return outputs_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("mm5445", 1, [&] {
      archive.sync("clock", clock_);
      archive.sync("off", off_);
      archive.sync("data", data_);
      archive.sync("shifted", shifted_);
      archive.sync("count", count_);
      archive.sync("outputs", outputs_);
    });
  }

private:
  bool clock_ = false;
  bool off_ = false;
  bool data_ = false;
  std::uint64_t shifted_ = 0;
  std::int32_t count_ = 0;
  std::uint64_t outputs_ = 0;
};

} // namespace vitrine::devices

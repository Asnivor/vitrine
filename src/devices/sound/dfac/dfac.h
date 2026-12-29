// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/dfac.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Apple's Digitally Filtered Audio Chip, between the sound chip and the speaker of the Macintosh LC and its kin: a
// volume control set over three wires. See README.md.
class Dfac {
public:
  void reset() { *this = Dfac(); }

  // The lines: a bit is taken as the clock rises, and the eight taken last are put to use as the latch does.
  void set_lines(bool clock, bool data, bool latch) {
    if (clock && !clock_) {
      shifter_ = static_cast<std::uint8_t>((shifter_ >> 1) | (data ? 0x80 : 0));
    }
    if (latch && !latch_) {
      settings_ = shifter_;
    }
    clock_ = clock;
    latch_ = latch;
  }
  [[nodiscard]] std::uint8_t settings() const { return settings_; }

  // A level as it leaves the chip.
  [[nodiscard]] int apply(int level) const {
    // -18 dB to 0 in steps of 3, as 65536ths; the first is silence
    constexpr std::array<int, 8> kGains = {0, 8250, 11654, 16462, 23253, 32846, 46396, 65536};
    constexpr int kPlayback = 0x02;
    if ((settings_ & kPlayback) == 0) {
      return 0;
    }
    return static_cast<int>(std::int64_t{level} * kGains[static_cast<std::size_t>(settings_ >> 5)] / 65536);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("DFAC", 1, [&] {
      archive.sync("Clock", clock_);
      archive.sync("Latch", latch_);
      archive.sync("Shifter", shifter_);
      archive.sync("Settings", settings_);
    });
  }

private:
  bool clock_ = false;
  bool latch_ = false;
  std::uint8_t shifter_ = 0;
  std::uint8_t settings_ = 0;
};

} // namespace vitrine::devices

// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles, Jonathan Gevaryahu
// Derived from: MAME @ db241df3f0 src/devices/sound/hc55516.cpp (thanks to Zonn Moore)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/hc55516/hc55516.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kSyllabicMask = 0xFC0;
constexpr int kSyllabicShift = 6;
constexpr int kSyllabicStep = 0xFC1; // -63 in 12 bits
constexpr int kLeakShift = 4;
constexpr int kLimit = 0x180;

// The lowest ten bits as a signed number.
int ten_bits(int value) { return ((value & 0x3FF) ^ 0x200) - 0x200; }

} // namespace

void Hc55516::reset() {
  clock_ = false;
  recent_ = 0;
  syllabic_ = 0x3F; // as after a while of silence
  integrator_ = 0;
}

void Hc55516::set_clock(bool high, bool bit) {
  if (high != clock_) {
    clock_ = high;
    clock_edge(high, bit);
  }
}

void Hc55516::clock_edge(bool rising, bool bit) {
  constexpr int kRecentMask = 7;
  const bool frozen = (integrator_ >= kLimit && !bit) || (integrator_ <= -kLimit && bit);
  int change = 0;
  if (rising) {
    recent_ = static_cast<std::uint8_t>((recent_ << 1 | (bit ? 1 : 0)) & kRecentMask);
    if (!frozen) {
      // Three bits the same: the step grows. Otherwise it shrinks.
      syllabic_ += (~syllabic_ & kSyllabicMask) >> kSyllabicShift;
      if (recent_ != 0 && recent_ != kRecentMask) {
        syllabic_ += kSyllabicStep;
      }
    }
    syllabic_ &= 0xFFF;
    change = ten_bits((~integrator_ >> kLeakShift) + 1);
  } else {
    const int step = std::max(2, syllabic_ >> 6);
    change = (recent_ & 1) != 0 ? -step : step;
  }
  if (!frozen) {
    integrator_ = ten_bits(integrator_ + change);
  }
}

void Hc55516::sync_state(emu::StateArchive& archive) {
  archive.section("hc55516", 1, [&] {
    archive.sync("clock", clock_);
    archive.sync("recent", recent_);
    archive.sync("syllabic", syllabic_);
    archive.sync("integrator", integrator_);
  });
}

} // namespace vitrine::devices

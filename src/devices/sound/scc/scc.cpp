// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/scc/scc.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// A period below 9 leaves the channel where it is (the chip's counter can't step that fast: the community's
// measurements found such channels hold their sample).
constexpr int kMinPeriod = 9;

} // namespace

void Scc::reset() {
  period_.fill(0);
  vol_.fill(0);
  count_.fill(1);
  pos_.fill(0);
  enable_ = 0;
  deform_ = 0;
  // (the wavetables keep what they hold: RAM)
}

std::uint8_t Scc::read(std::uint8_t reg) const {
  if (reg < 0x80) {
    return wave_[reg];
  }
  return 0xFF;
}

int Scc::sample(int ch) const {
  const auto c = static_cast<std::size_t>(ch);
  const std::size_t table = ch == 4 ? 3 : c; // channels 4 and 5 share the fourth table
  return static_cast<std::int8_t>(wave_[table * 32 + static_cast<std::size_t>(pos_[c])]) * vol_[c];
}

int Scc::mix() const {
  int sum = 0;
  for (int ch = 0; ch < kChannels; ++ch) {
    if ((enable_ & (1 << ch)) != 0) {
      sum += sample(ch);
    }
  }
  // (at 75: a channel at full swing and volume is about 5000, near one of the PSG's channels at full)
  return sum * volume_ * 35 / 1000;
}

void Scc::emit(StereoSynth& out, std::uint32_t at) {
  const int l = mix();
  if (l != level_) {
    out.add_delta(at, l - level_, l - level_);
    level_ = l;
  }
}

void Scc::update(StereoSynth& out, std::uint32_t time) {
  while (now_ < time) {
    // the next step of any channel that steps
    int step = static_cast<int>(std::min<std::uint32_t>(time - now_, 1u << 20));
    bool any = false;
    for (int ch = 0; ch < kChannels; ++ch) {
      const auto c = static_cast<std::size_t>(ch);
      if (period_[c] >= kMinPeriod) {
        step = std::min(step, count_[c]);
        any = true;
      }
    }
    if (!any) {
      now_ = time;
      return;
    }
    now_ += static_cast<std::uint32_t>(step);
    bool changed = false;
    for (int ch = 0; ch < kChannels; ++ch) {
      const auto c = static_cast<std::size_t>(ch);
      if (period_[c] < kMinPeriod) {
        continue;
      }
      count_[c] -= step;
      if (count_[c] <= 0) {
        count_[c] += period_[c] + 1;
        pos_[c] = (pos_[c] + 1) & 31;
        changed = true;
      }
    }
    if (changed) {
      emit(out, now_);
    }
  }
}

void Scc::write(std::uint8_t reg, std::uint8_t value, StereoSynth& out, std::uint32_t time) {
  update(out, time);
  if (reg < 0x80) {
    wave_[reg] = value;
  } else if (reg < 0xA0) {
    const int r = reg & 0x0F;
    if (r < 10) {
      auto& p = period_[static_cast<std::size_t>(r >> 1)];
      p = (r & 1) == 0 ? (p & 0xF00) | value : (p & 0x0FF) | ((value & 0x0F) << 8);
      if ((deform_ & 0x20) != 0) {
        // (the test register's bit 5: a period write restarts the channel's wavetable)
        pos_[static_cast<std::size_t>(r >> 1)] = 0;
      }
    } else if (r < 15) {
      vol_[static_cast<std::size_t>(r - 10)] = value & 0x0F;
    } else {
      enable_ = value & 0x1F;
    }
  } else if (reg >= 0xE0) {
    deform_ = value;
  }
  emit(out, time);
}

void Scc::end_frame(StereoSynth& out, std::uint32_t length) {
  update(out, length);
  now_ -= length;
}

void Scc::sync_state(emu::StateArchive& ar) {
  ar.section("scc", 1, [&] {
    ar.sync_array("wave", std::span(wave_));
    ar.sync_array("period", std::span(period_));
    ar.sync_array("vol", std::span(vol_));
    ar.sync_array("count", std::span(count_));
    ar.sync_array("pos", std::span(pos_));
    ar.sync("enable", enable_);
    ar.sync("deform", deform_);
    ar.sync("now", now_);
    ar.sync("level", level_);
  });
}

} // namespace vitrine::devices

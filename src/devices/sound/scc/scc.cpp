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
  scc_plus_ = false;
  // (the wavetables keep what they hold: RAM)
}

std::uint8_t Scc::read(std::uint8_t reg) const {
  if (reg < (scc_plus_ ? 0xA0 : 0x80)) {
    return wave_[reg];
  }
  return 0xFF; // (the registers are write-only; reading the test register gives &FF, as MAME's test_r)
}

int Scc::sample(int ch) const {
  const auto c = static_cast<std::size_t>(ch);
  const std::size_t table = scc_plus_ ? c : (ch == 4 ? 3 : c); // SCC+ has a fifth table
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
  if (scc_plus_ && reg < 0xA0) {
    wave_[reg] = value;
  } else if (!scc_plus_ && reg < 0x80) {
    wave_[reg] = value;
    if (reg >= 0x60) {
      wave_[0x60 + (reg & 0x1F)] = value;
      wave_[0x80 + (reg & 0x1F)] = value;
    }
  } else if (scc_plus_ ? reg >= 0xA0 && reg < 0xC0 : reg >= 0x80 && reg < 0xA0) {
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
  } else if (k052539_ ? (reg >= 0xC0 && reg < 0xE0) : reg >= 0xE0) {
    deform_ = value;
  }
  emit(out, time);
}

void Scc::end_frame(StereoSynth& out, std::uint32_t length) {
  update(out, length);
  now_ -= length;
}

void Scc::sync_state(emu::StateArchive& ar) {
  ar.section("scc", 2, [&] {
    ar.sync_array("wave", ar.section_version() >= 2 ? std::span(wave_) : std::span(wave_).first(128));
    ar.sync_array("period", std::span(period_));
    ar.sync_array("vol", std::span(vol_));
    ar.sync_array("count", std::span(count_));
    ar.sync_array("pos", std::span(pos_));
    ar.sync("enable", enable_);
    ar.sync("deform", deform_);
    if (!ar.is_reading() || ar.section_version() >= 2) {
      ar.sync("scc_plus", scc_plus_);
    }
    ar.sync("now", now_);
    ar.sync("level", level_);
  });
}

} // namespace vitrine::devices

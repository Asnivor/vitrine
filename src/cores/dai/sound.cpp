// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/dai/sound.h"

#include <algorithm>
#include <cstddef>

#include "common/least.h"

namespace vitrine::cores::dai {
namespace {

// The noise is a transistor's, squared by a flip-flop. Here a shift register decides every 32 us whether it changes.
constexpr int kNoiseCycles = 64;
constexpr std::uint32_t kNoiseSeed = 1;

struct Mix {
  int left;
  int right;
};
// Hundredths of the loudest: 3.3k to its own side, or 5.6k to each.
constexpr std::array<Mix, 4> kMix = {{{100, 0}, {59, 59}, {0, 100}, {59, 59}}};

constexpr int kStep = 8; // of 15, at one per cent: the four sources together stay inside 16 bits

} // namespace

void Sound::power_on(std::int64_t now) {
  run_to(now);
  counters_.reset();
  counters_.gate(0, true);
  gate_closes_ = kNever;
  counters_.gate(1, true);
  counters_.gate(2, true);
  noise_register_ = kNoiseSeed;
  noise_ = false;
  volumes_.fill(0);
  update();
}

void Sound::run_to(std::int64_t now) {
  while (now_ < now) {
    if (now_ >= gate_closes_) {
      gate_closes_ = kNever;
      counters_.gate(0, false);
      update();
    }
    std::int64_t quiet = least(now, next_noise_, gate_closes_) - now_;
    if (now_ >= next_noise_) {
      next_noise_ = now_ + kNoiseCycles;
      const std::uint32_t feedback = (noise_register_ ^ (noise_register_ >> 3)) & 1;
      noise_register_ = (noise_register_ >> 1) | (feedback << 16);
      noise_ = noise_ != ((noise_register_ & 1) != 0);
      update();
      continue;
    }
    for (int channel = 0; channel < kChannels; ++channel) {
      quiet = std::min<std::int64_t>(quiet, counters_.quiet_clocks(channel));
    }
    if (quiet > 0) {
      for (int channel = 0; channel < kChannels; ++channel) {
        counters_.skip(channel, static_cast<int>(quiet));
      }
      now_ += quiet;
      continue;
    }
    for (int channel = 0; channel < kChannels; ++channel) {
      counters_.clock(channel);
    }
    ++now_;
    update();
  }
}

void Sound::set_volume(int percent) {
  amplitude_ = percent * kStep;
  update();
}

void Sound::write_volumes(int reg, std::uint8_t value, std::int64_t now) {
  run_to(now);
  const auto first = static_cast<std::size_t>(reg) * 2;
  volumes_[first] = value & 0x0F;
  volumes_[first + 1] = value >> 4;
  update();
}

void Sound::write_counter(int reg, std::uint8_t value, std::int64_t now) {
  run_to(now);
  counters_.write(reg, value);
  update();
}

void Sound::open_gate_until(std::int64_t end, std::int64_t now) {
  run_to(now);
  gate_closes_ = end > now ? end : kNever;
  counters_.gate(0, end > now);
  update();
}

void Sound::update() {
  int left = 0;
  int right = 0;
  for (std::size_t source = 0; source < volumes_.size(); ++source) {
    const bool high = source < kChannels ? counters_.output(static_cast<int>(source)) : noise_;
    if (high) {
      const int level = volumes_[source] * amplitude_;
      left += level * kMix[source].left / 100;
      right += level * kMix[source].right / 100;
    }
  }
  if (left != left_ || right != right_) {
    const std::int64_t cycle = std::clamp<std::int64_t>(now_ - frame_start_, 0, frame_cycles_ - 1);
    synth_.add_delta(static_cast<std::uint32_t>(cycle * clocks_per_cycle_), left - left_, right - right_);
    left_ = left;
    right_ = right;
  }
}

void Sound::sync_state(emu::StateArchive& archive) {
  archive.section("sound", 1, [&] {
    counters_.sync_state(archive);
    archive.sync("now", now_);
    archive.sync("frame_start", frame_start_);
    archive.sync("next_noise", next_noise_);
    archive.sync("noise_register", noise_register_);
    archive.sync("noise", noise_);
    archive.sync("gate_closes", gate_closes_);
    archive.sync_array("volumes", std::span(volumes_));
    archive.sync("left", left_);
    archive.sync("right", right_);
  });
}

} // namespace vitrine::cores::dai

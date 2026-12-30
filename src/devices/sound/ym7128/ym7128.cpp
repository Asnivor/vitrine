// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: 86Box @ be2200c23e src/sound/snd_ym7128.c, src/include/86box/snd_ym7128.h (GPL-2.0-or-later), Copyright
// the 86Box contributors

#include "devices/sound/ym7128/ym7128.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

constexpr int kLevelBits = 16;
constexpr int kFilterBits = 5;

// Steps of 2 dB down from the last, which is all of it; the first is nothing. A sixth bit turns the wave over.
constexpr std::array<std::int32_t, 32> kLevels = [] {
  std::array<std::int32_t, 32> levels{};
  double level = 1 << kLevelBits;
  for (std::size_t index = levels.size() - 1; index > 0; --index) {
    levels[index] = static_cast<std::int32_t>(level);
    level /= 1.25963;
  }
  return levels;
}();

std::int64_t scaled(std::int64_t sample, std::uint8_t setting) {
  const std::int64_t level = kLevels[setting & 0x1F];
  return sample * ((setting & 0x20) != 0 ? -level : level) >> kLevelBits;
}

// Six bits with a sign: from -1 up to 31/32.
int coefficient(std::uint8_t setting) { return (setting & 0x1F) - (setting & 0x20); }

} // namespace

void Ym7128::set_pins(bool data, bool clock, bool word) {
  if (clock && !clock_)
    shifted_ = static_cast<std::uint8_t>(shifted_ << 1 | (data ? 1 : 0));
  if (word != word_) {
    if (word)
      selected_ = shifted_ & 0x1F;
    else if (selected_ < kRegisters)
      registers_[selected_] = shifted_ & 0x3F;
    shifted_ = 0;
  }
  clock_ = clock;
  word_ = word;
}

std::int64_t Ym7128::delayed(std::size_t tap) const {
  constexpr std::size_t kStep = kDelay / 31; // 3.2 ms
  return memory_[(place_ + kDelay - (registers_[kPlaces + tap] & 0x1F) * kStep) % kDelay];
}

std::array<int, 2> Ym7128::step(int sample) {
  constexpr std::int64_t kMost = 1 << 20; // a filter that sings stays in here
  const std::int64_t back = delayed(0);
  const std::int64_t filtered =
      (back * coefficient(registers_[kFilter]) + std::int64_t{before_} * coefficient(registers_[kFilter + 1])) >>
      kFilterBits;
  before_ = static_cast<std::int32_t>(back);
  memory_[place_] = static_cast<std::int32_t>(
      std::clamp(scaled(sample, registers_[kIn]) + scaled(filtered, registers_[kBack]), -kMost, kMost));

  std::array<int, 2> out{};
  for (std::size_t side = 0; side < kSides; ++side) {
    std::int64_t total = 0;
    for (std::size_t tap = 0; tap < kTaps; ++tap)
      total += scaled(delayed(tap + 1), registers_[side * kTaps + tap]);
    out[side] = static_cast<int>(scaled(total, registers_[kOut + side]));
  }
  place_ = static_cast<std::uint32_t>((place_ + 1) % kDelay);
  return out;
}

void Ym7128::sync_state(emu::StateArchive& archive) {
  archive.section("ym7128", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("shifted", shifted_);
    archive.sync("selected", selected_);
    archive.sync("clock", clock_);
    archive.sync("word", word_);
    archive.sync_array("memory", std::span(memory_));
    archive.sync("place", place_);
    archive.sync("before", before_);
  });
  if (archive.is_reading())
    place_ %= kDelay;
}

} // namespace vitrine::devices

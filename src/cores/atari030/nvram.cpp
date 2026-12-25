// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/nvram.h"

#include "cores/atari030/clocks.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::atari030 {
namespace {
constexpr int kRegisterB = 11;
constexpr std::uint8_t kBinary24Hour = 0x06;
constexpr int kFirstYear = 1968; // the clock's year 0 (Atari's TOS; Hatari nvram.c)

// The bytes' places, from register 14 on.
constexpr std::size_t kLanguage = 20 - 14;
constexpr std::size_t kKeyboard = 21 - 14;
constexpr std::size_t kVideo = 28 - 14;
constexpr std::size_t kChecksum = 62 - 14; // over the 48 before it: its complement, then itself
} // namespace

Nvram::Nvram(const Defaults& defaults) : defaults_(defaults) {
  restore();
  chip_.set_address(kRegisterB);
  chip_.write(kBinary24Hour);
  chip_.set_time(1993 - kFirstYear, 1, 4, 2, 9, 0, 0); // a Monday
  chip_.set_address(0);
}

void Nvram::restore() {
  // Hatari 2.6.1 src/nvram.c, the settings it starts from, with the language, keyboard and video mode put in
  std::array<std::uint8_t, devices::Mc146818::kRamSize> ram{0, 0, 0, 0, 0, 0, 0, 0, 17, 46, 32, 1, 255, 0, 1, 10, 135};
  ram[kLanguage] = defaults_.language;
  ram[kKeyboard] = defaults_.language;
  ram[kVideo] = defaults_.video_high;
  ram[kVideo + 1] = defaults_.video_low;
  int sum = 0;
  for (std::size_t i = 0; i < kChecksum; ++i) {
    sum += ram[i];
  }
  ram[kChecksum] = static_cast<std::uint8_t>(~sum);
  ram[kChecksum + 1] = static_cast<std::uint8_t>(sum);
  chip_.set_ram(ram);
}

void Nvram::advance(std::int64_t ticks) {
  fraction_ += ticks * 1'000'000;
  if (fraction_ >= kMasterClock) {
    chip_.advance(static_cast<int>(fraction_ / kMasterClock));
    fraction_ %= kMasterClock;
  }
}

std::vector<std::uint8_t> Nvram::save() const {
  const auto ram = chip_.ram();
  return {ram.begin(), ram.end()};
}

void Nvram::load(std::span<const std::uint8_t> data) {
  if (data.size() == static_cast<std::size_t>(devices::Mc146818::kRamSize)) {
    chip_.set_ram(data);
  } else {
    restore();
  }
}

void Nvram::sync_state(emu::StateArchive& archive) {
  chip_.sync_state(archive);
  archive.sync("ClockFraction", fraction_);
}

} // namespace vitrine::cores::atari030

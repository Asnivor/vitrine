// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/rtc/mc146818/mc146818.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::atari030 {

// The battery-backed clock and its 50 bytes of settings, which the TT and the Falcon keep in an MC146818A: the language,
// the keyboard, the Falcon's video mode and what to boot from.
class Nvram {
public:
  // How the settings start: the language's number in TOS's list, and the Falcon's video mode.
  struct Defaults {
    std::uint8_t language = 0;
    std::uint8_t video_high = 0;
    std::uint8_t video_low = 0;
  };

  explicit Nvram(const Defaults& defaults);

  // FF8961, the register's number, and FF8963, its value.
  std::uint8_t read(bool data) { return data ? chip_.read() : chip_.address(); }
  void write(bool data, std::uint8_t value) {
    if (data) {
      chip_.write(value);
    } else {
      chip_.set_address(value);
    }
  }
  void advance(std::int64_t ticks); // of the master clock
  [[nodiscard]] bool irq() const { return chip_.irq(); }

  [[nodiscard]] std::vector<std::uint8_t> save() const;
  void load(std::span<const std::uint8_t> data);

  void sync_state(emu::StateArchive& archive);

private:
  void restore();

  Defaults defaults_;
  devices::Mc146818 chip_;
  std::int64_t fraction_ = 0;
};

} // namespace vitrine::cores::atari030

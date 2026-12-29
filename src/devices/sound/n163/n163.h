// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The sound of Namco's 163: one to eight voices that read waves of four bits out of the chip's 128 bytes of RAM, which
// has their registers too. One voice is worked on in every fifteen cycles of the processor's.
class N163 {
public:
  static constexpr std::size_t kRamSize = 128;

  // The RAM keeps what it has: it can be on a battery.
  void reset() {
    address_ = 0;
    left_ = kCycles;
    voice_ = 0;
    levels_.fill(0);
    on_ = true;
  }

  void write_address(std::uint8_t value) { address_ = value; }
  void write_data(std::uint8_t value) {
    ram_[address_ & 0x7F] = value;
    step();
  }
  std::uint8_t read_data() {
    const std::uint8_t value = ram_[address_ & 0x7F];
    step();
    return value;
  }
  void enable(bool on) { on_ = on; }

  void tick() {
    if (--left_ == 0) {
      left_ = kCycles;
      play();
    }
  }

  // The voices' mean, times eight and with the middle at 0, as the chip gives each its turn: -960 to 840.
  [[nodiscard]] int level() const {
    int sum = 0;
    const std::size_t voices = count();
    for (std::size_t voice = 0; voice < voices; ++voice) {
      sum += levels_[7 - voice];
    }
    return sum * 8 / static_cast<int>(voices);
  }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("n163", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("levels", std::span(levels_));
      archive.sync("address", address_);
      archive.sync("left", left_);
      archive.sync("voice", voice_);
      archive.sync("on", on_);
    });
    voice_ &= 7;
  }

private:
  static constexpr std::uint8_t kCycles = 15;

  [[nodiscard]] std::size_t count() const { return (ram_[0x7F] >> 4 & 7U) + 1U; }
  void step() {
    if ((address_ & 0x80) != 0) {
      address_ = static_cast<std::uint8_t>(0x80 | ((address_ + 1) & 0x7F));
    }
  }
  void play() {
    voice_ = voice_ + 1U < count() ? static_cast<std::uint8_t>(voice_ + 1) : std::uint8_t{0};
    const std::size_t number = 7U - voice_; // the last eight bytes are the first voice's
    if (!on_) {
      levels_[number] = 0;
      return;
    }
    const auto its = std::span(ram_).subspan(0x40 + number * 8, 8);
    const std::uint32_t pitch = its[0] | static_cast<std::uint32_t>(its[2]) << 8 | (its[4] & 3U) << 16;
    const std::uint32_t length = (256U - (its[4] & 0xFCU)) << 16;
    std::uint32_t phase = its[1] | static_cast<std::uint32_t>(its[3]) << 8 | static_cast<std::uint32_t>(its[5]) << 16;
    phase = (phase + pitch) % length;
    its[1] = static_cast<std::uint8_t>(phase);
    its[3] = static_cast<std::uint8_t>(phase >> 8);
    its[5] = static_cast<std::uint8_t>(phase >> 16);
    const std::uint32_t place = ((phase >> 16) + its[6]) & 0xFFU;
    const int wave = ram_[place / 2] >> (place % 2 * 4) & 15;
    constexpr int kMiddle = 8;
    levels_[number] = static_cast<std::int16_t>((wave - kMiddle) * (its[7] & 15));
  }

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::int16_t, 8> levels_{}; // by the registers' order
  std::uint8_t address_ = 0;
  std::uint8_t left_ = kCycles;
  std::uint8_t voice_ = 0;
  bool on_ = true;
};

} // namespace vitrine::devices

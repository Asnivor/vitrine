// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Grgo Ružičanin and funacan contributors
// Copyright (c) 2026 ACR-GD
// Derived from: Funacan @ 7517ca0727 src/bus/bus.cpp (read_lockout, write_lockout)
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::acan {

// UMC's UM6650, which is in every cartridge: 16 bytes of ROM and 32 of RAM behind an address and a data port. The
// console's ROM tries the RAM, and starts only a cartridge whose sixteen bytes it likes.
class Lockout {
public:
  static constexpr std::size_t kKeySize = 16;

  // Without the chip's ROM: a key that the console's ROM takes. It looks at part of the text and at the sums.
  Lockout() {
    constexpr std::array<std::uint8_t, 12> kText = {'U', 'M', 0, 0, 0, 0, 0, 0, ' ', '(', 'C', ')'};
    std::ranges::copy(kText, key_.begin());
    unsigned bytes = 0;
    unsigned words = 0;
    for (std::size_t index = 0; index < kText.size(); ++index) {
      bytes += kText[index];
      words += index % 2 == 0 ? kText[index] : 0U; // of words, the sums' lower bytes
    }
    const auto low = [](unsigned value) { return static_cast<std::uint8_t>(value & 0xFF); };
    key_[12] = low(bytes);
    key_[13] = low(0U - bytes);
    key_[14] = low(words);
    key_[15] = low(0U - words);
  }

  void set_key(std::span<const std::uint8_t> key) {
    std::ranges::copy(key.first(std::min(key.size(), key_.size())), key_.begin());
  }
  // As a cartridge goes in. The console's reset doesn't come to it.
  void power_on() {
    address_ = kAddresses - 1;
    ram_.fill(0);
  }

  [[nodiscard]] std::uint8_t read(bool address) const {
    if (address) {
      return address_;
    }
    if (address_ >= kKeyAt && address_ < kKeyAt + kKeySize) {
      return key_[address_ - kKeyAt];
    }
    return address_ >= kRamAt && address_ < kRamAt + ram_.size() ? ram_[address_ - kRamAt] : std::uint8_t{0};
  }
  void write(bool address, std::uint8_t value) {
    if (address) {
      address_ = value % kAddresses;
    } else if (address_ >= kRamAt && address_ < kRamAt + ram_.size()) {
      ram_[address_ - kRamAt] = value;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.sync("lockout_address", address_);
    archive.sync_array("lockout_ram", std::span(ram_));
  }

private:
  static constexpr std::uint8_t kAddresses = 0x80;
  static constexpr std::size_t kKeyAt = 0x20;
  static constexpr std::size_t kRamAt = 0x40;

  std::array<std::uint8_t, kKeySize> key_{};
  std::array<std::uint8_t, 32> ram_{};
  std::uint8_t address_ = kAddresses - 1;
};

} // namespace vitrine::cores::acan

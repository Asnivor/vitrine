// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/nvram/ngp_flash/ngp_flash.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::ngp {

// A Neo Geo Pocket cartridge: one flash chip, or two for a game of more than 2M.
class Cartridge {
public:
  static constexpr std::size_t kLargest = 0x400000;

  // Throws std::runtime_error for what is no cartridge.
  static void check(std::span<const std::uint8_t> image);

  void insert(std::span<const std::uint8_t> image);
  void remove();
  void power_on();
  [[nodiscard]] bool present() const { return !data_.empty(); }

  [[nodiscard]] std::uint8_t read(int chip, std::uint32_t address) {
    return chips_[static_cast<std::size_t>(chip)].read(address);
  }
  [[nodiscard]] std::uint8_t look(int chip, std::uint32_t address) const {
    return chips_[static_cast<std::size_t>(chip)].look(address);
  }
  void write(int chip, std::uint32_t address, std::uint8_t value) {
    chips_[static_cast<std::size_t>(chip)].write(address, value);
  }
  [[nodiscard]] std::span<std::uint8_t> data() { return data_; }
  [[nodiscard]] std::span<const std::uint8_t> original() const { return original_; } // as it was bought

  void sync_state(emu::StateArchive& archive);

private:
  std::vector<std::uint8_t> data_;
  std::vector<std::uint8_t> original_;
  std::array<devices::NgpFlash, 2> chips_;
};

} // namespace vitrine::cores::ngp

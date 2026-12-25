// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ti99/cartridge.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::ti99 {

// Up to eight of TI's GROMs (TMC0430) on one port. Each has 6K and an address counter of its own, but they all count
// together, so one counter stands for them. A byte is fetched ahead of its read. A command module's GROMs are in the
// upper five places; the caller gives the module that is in, if any.
class GromPort {
public:
  static constexpr std::size_t kChipBytes = 6144;

  void load(std::size_t chip, std::span<const std::uint8_t> data) {
    const auto place = data_.begin() + static_cast<std::ptrdiff_t>(chip * kSlot);
    std::copy_n(data.begin(), kChipBytes, place);
    // The fourth 2K selects both upper banks (TMC0430 behaviour described in tmc0430.cpp). Their outputs combine.
    for (std::size_t at = 0; at < kBank; ++at) {
      place[static_cast<std::ptrdiff_t>(kChipBytes + at)] = data[kBank + at] | data[2 * kBank + at];
    }
  }

  void reset() {
    address_ = 0;
    buffer_ = 0;
    second_write_ = false;
    select_ = 0;
  }

  std::uint8_t read_data(const Cartridge* module = nullptr) {
    const std::uint8_t data = buffer_;
    prefetch(module);
    return data;
  }
  // The visible address is already one byte beyond the buffered byte, and reading it destroys it (Bunyard, Hardware
  // Manual section 2.5.3).
  std::uint8_t read_address() {
    second_write_ = false;
    const auto high = static_cast<std::uint8_t>(address_ >> 8);
    address_ = static_cast<std::uint16_t>((address_ & 0xFF) * 0x101);
    return high;
  }
  // A data write still clocks the ROM.
  void write_data(const Cartridge* module = nullptr) { prefetch(module); }
  // Address pairs arrive high first.
  void write_address(std::uint8_t value, const Cartridge* module = nullptr) {
    address_ = static_cast<std::uint16_t>((address_ << 8) | value);
    select_ = address_ & 0xE000;
    second_write_ = !second_write_;
    if (!second_write_) {
      prefetch(module);
    }
  }
  [[nodiscard]] bool half_written() const { return second_write_; }

  void sync_state(emu::StateArchive& archive) {
    archive.sync("grom_address", address_);
    archive.sync("buffer", buffer_);
    archive.sync("second_write", second_write_);
    archive.sync("grom_select", select_);
  }

private:
  static constexpr std::size_t kSlot = 8192;
  static constexpr std::size_t kBank = 2048;

  // Only the low 13 counter bits advance within one chip.
  void prefetch(const Cartridge* module) {
    buffer_ = module != nullptr && address_ >= Cartridge::kBase ? module->grom_[address_ - Cartridge::kBase]
                                                                : data_[address_];
    address_ = static_cast<std::uint16_t>(select_ | ((address_ + 1) & 0x1FFF));
    second_write_ = false;
  }

  std::array<std::uint8_t, 8 * kSlot> data_{};
  std::uint16_t address_ = 0;
  std::uint8_t buffer_ = 0;
  bool second_write_ = false;
  std::uint16_t select_ = 0;
};

} // namespace vitrine::cores::ti99

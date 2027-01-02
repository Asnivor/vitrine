// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace vitrine::cores::jaguar {

// What Tom's 64-bit bus goes to: 2M of DRAM from address 0, the cartridge from 800000h, the boot ROM from E00000h. All
// of it big-endian. A Jaguar CD has a ROM of its own, which it puts before the cartridge or takes away.
class Memory {
public:
  static constexpr std::uint32_t kRamSize = 0x200000;
  static constexpr std::uint32_t kCartridgeStart = 0x800000;
  static constexpr std::uint32_t kCartridgeSize = 0x600000;
  static constexpr std::uint32_t kBootStart = 0xE00000;
  static constexpr std::uint32_t kBootSize = 0x20000;
  static constexpr std::uint32_t kChipsStart = 0xF00000;

  Memory() : ram_(kRamSize), cartridge_(kCartridgeSize, 0xFF), boot_(kBootSize) {}

  template <std::unsigned_integral T>
  [[nodiscard]] T read(std::uint32_t address) const {
    address &= 0xFFFFFFU & ~static_cast<std::uint32_t>(sizeof(T) - 1);
    if (address < kCartridgeStart)
      return get<T>(ram_, address & (kRamSize - 1));
    if (address < kBootStart) {
      const std::uint32_t place = address - kCartridgeStart;
      return unit_rom_shown_ && place < unit_rom_.size() ? get<T>(unit_rom_, place) : get<T>(cartridge_, place);
    }
    return get<T>(boot_, address & (kBootSize - 1));
  }

  // The DRAM is seen again up to 3FFFFFh; above that there is none.
  template <std::unsigned_integral T>
  void write(std::uint32_t address, T value) {
    address &= 0xFFFFFFU & ~static_cast<std::uint32_t>(sizeof(T) - 1);
    if (address < 2 * kRamSize)
      put<T>(ram_, address & (kRamSize - 1), value);
  }

  void insert_cartridge(std::span<const std::uint8_t> image) {
    std::ranges::fill(cartridge_, std::uint8_t{0xFF});
    std::ranges::copy(image.first(std::min<std::size_t>(image.size(), kCartridgeSize)), cartridge_.begin());
  }

  void set_unit_rom(std::span<const std::uint8_t> rom) { unit_rom_.assign(rom.begin(), rom.end()); }
  void show_unit_rom(bool shown) { unit_rom_shown_ = shown; }
  [[nodiscard]] bool unit_rom_shown() const { return unit_rom_shown_; }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> cartridge() { return cartridge_; }
  [[nodiscard]] std::span<std::uint8_t> boot() { return boot_; }

private:
  template <std::unsigned_integral T>
  static T swap(T value) {
    if constexpr (std::endian::native == std::endian::big || sizeof(T) == 1) {
      return value;
    } else {
      T result = 0;
      for (std::size_t i = 0; i < sizeof(T); ++i)
        result = static_cast<T>(result << 8 | (value >> 8 * i & 0xFF));
      return result;
    }
  }
  template <std::unsigned_integral T>
  static T get(const std::vector<std::uint8_t>& from, std::uint32_t at) {
    T value;
    std::memcpy(&value, from.data() + at, sizeof(T));
    return swap(value);
  }
  template <std::unsigned_integral T>
  static void put(std::vector<std::uint8_t>& to, std::uint32_t at, T value) {
    value = swap(value);
    std::memcpy(to.data() + at, &value, sizeof(T));
  }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> cartridge_;
  std::vector<std::uint8_t> boot_;
  std::vector<std::uint8_t> unit_rom_;
  bool unit_rom_shown_ = false; // the unit's state has it
};

} // namespace vitrine::cores::jaguar

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/include/ymir/hw/cart/*, src/ymir/hw/cart/cart_impl_bup.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::saturn {

// What is in the slot on the console's top. It is asked by words, 2000000h to 4FFFFFFh.
class Cartridge {
public:
  enum class Kind : std::uint8_t { None, Backup, Memory1M, Memory4M, Rom };
  static constexpr std::size_t kBackup = 0x80000, kMostRom = 0x2000000;

  // The RAM is clear when it goes in.
  void insert(Kind kind) {
    kind_ = kind;
    const std::size_t size = kind == Kind::Memory1M ? 0x100000 : kind == Kind::Memory4M ? 0x400000 : 0;
    memory_.assign(size, 0);
  }
  void set_rom(std::span<const std::uint8_t> rom) { rom_.assign(rom.begin(), rom.end()); }
  void clear() { std::ranges::fill(memory_, std::uint8_t{0}); }
  [[nodiscard]] Kind kind() const { return kind_; }
  [[nodiscard]] std::span<std::uint8_t> backup() { return backup_; }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  [[nodiscard]] std::uint16_t read(std::uint32_t address) const {
    constexpr std::uint32_t kKind = 0x4FFFFFE;
    address &= ~1U;
    if (address == kKind) {
      return static_cast<std::uint16_t>(0xFF00 | mark());
    }
    if (kind_ == Kind::Backup) {
      return address >= kUpper ? static_cast<std::uint16_t>(0xFF00 | backup_[address / 2 % kBackup]) : kOpen;
    }
    if (kind_ == Kind::Rom) {
      if (rom_.empty() || address >= kUpper) {
        return kOpen;
      }
      const std::size_t at = (address - 0x2000000) % rom_.size();
      return at + 1 < rom_.size() ? static_cast<std::uint16_t>(rom_[at] << 8 | rom_[at + 1]) : kOpen;
    }
    const std::size_t at = place(address);
    return at < memory_.size() ? static_cast<std::uint16_t>(memory_[at] << 8 | memory_[at + 1]) : kOpen;
  }
  void write(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
    address &= ~1U;
    if (kind_ == Kind::Backup) {
      if (address >= kUpper && (mask & 0xFF) != 0) {
        backup_[address / 2 % kBackup] = static_cast<std::uint8_t>(value);
      }
      return;
    }
    const std::size_t at = place(address);
    if (at < memory_.size()) {
      if ((mask & 0xFF00) != 0) {
        memory_[at] = static_cast<std::uint8_t>(value >> 8);
      }
      if ((mask & 0xFF) != 0) {
        memory_[at + 1] = static_cast<std::uint8_t>(value);
      }
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("saturn_cartridge", 1, [&] {
      Kind kind = kind_;
      archive.sync("kind", kind);
      if (archive.is_reading() && kind != kind_) {
        if (kind > Kind::Rom) {
          throw emu::StateError("saturn_cartridge: no such cartridge");
        }
        insert(kind);
      }
      if (kind_ == Kind::Backup) {
        archive.sync_array("backup", std::span(backup_));
      }
      if (!memory_.empty()) {
        archive.sync_array("memory", std::span(memory_));
      }
    });
  }

private:
  static constexpr std::uint32_t kUpper = 0x4000000; // the second half has a select line of its own
  static constexpr std::uint16_t kOpen = 0xFFFF;

  [[nodiscard]] std::uint8_t mark() const {
    switch (kind_) {
    case Kind::Backup:
      return 0x21;
    case Kind::Memory1M:
      return 0x5A;
    case Kind::Memory4M:
      return 0x5C;
    default:
      return 0xFF;
    }
  }
  // The smaller one has its two halves 2M apart.
  [[nodiscard]] std::size_t place(std::uint32_t address) const {
    constexpr std::size_t kNowhere = ~std::size_t{0};
    if (address < 0x2400000 || address >= 0x2800000) {
      return kNowhere;
    }
    if (kind_ == Kind::Memory1M) {
      return (address & 0x100000) != 0 ? kNowhere : (address & 0x7FFFF) | (address >> 2 & 0x80000);
    }
    return address & 0x3FFFFF;
  }

  Kind kind_ = Kind::None;
  std::vector<std::uint8_t> memory_, rom_;
  std::vector<std::uint8_t> backup_ = std::vector<std::uint8_t>(kBackup);
};

} // namespace vitrine::cores::saturn

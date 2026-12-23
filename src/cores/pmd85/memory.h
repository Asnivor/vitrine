// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pmd85 {

// The four ways the family lays out its memory. In all of them a reset puts the ROM at 0, until the program first
// writes to the motherboard's 8255, and the picture is the 16K at &C000.
enum class MemoryMap : std::uint8_t {
  k48K,  // PMD 85-1 and 85-2, Didaktik Alfa: RAM to &7FFF, then the ROM; after a reset the picture is at &4000 too
  k2A,   // PMD 85-2A: 64K of RAM, under a ROM at &8000 and &A000 that port C's bit 4 switches out
  k3,    // PMD 85-3: the same with 8K of ROM at &E000, and everywhere while port C's bit 5 is high
  kMato, // MAŤO: as the first, with 16K of ROM
};

class Memory {
public:
  static constexpr std::size_t kPictureSize = 0x4000;

  // `expanded` for the 256K board of the PMD 85-2A and 85-3.
  Memory(MemoryMap map, std::vector<std::uint8_t> rom, bool expanded);

  void power_on();
  void reset();
  // The motherboard's 8255 was written, which leaves port C's four upper pins like this.
  void set_lines(std::uint8_t port_c);

  [[nodiscard]] bool expanded() const { return expanded_; }
  // The expansion's register: a 16K bank, the quarter of the memory it appears in, and which picture is shown.
  void write_bank(std::uint8_t value);
  [[nodiscard]] std::uint8_t bank() const { return bank_; }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const {
    const std::uint8_t* page = read_pages_[address >> kPageBits];
    return page != nullptr ? page[address & kPageMask] : 0xFF;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* page = write_pages_[address >> kPageBits]; page != nullptr) {
      page[address & kPageMask] = value;
    }
  }
  // Whether a write there changes the picture.
  [[nodiscard]] bool in_picture(std::uint16_t address) const {
    const std::uint8_t* page = write_pages_[address >> kPageBits];
    return page != nullptr && page >= ram_.data() + picture_ && page < ram_.data() + picture_ + kPictureSize;
  }
  [[nodiscard]] std::span<const std::uint8_t> picture() const {
    return std::span<const std::uint8_t>(ram_).subspan(picture_, kPictureSize);
  }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPageBits = 10;
  static constexpr std::uint16_t kPageMask = 0x3FF;
  static constexpr std::size_t kPageSize = 0x400;
  static constexpr std::size_t kPages = 64;

  void lay_out();
  void show_rom(std::size_t address, std::size_t size);

  MemoryMap map_;
  bool expanded_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::array<const std::uint8_t*, kPages> read_pages_{};
  std::array<std::uint8_t*, kPages> write_pages_{};
  std::size_t picture_ = 0;
  bool started_ = false; // the ROM isn't at 0 any more
  bool rom_in_ = true;
  std::uint8_t bank_ = 0;
};

} // namespace vitrine::cores::pmd85

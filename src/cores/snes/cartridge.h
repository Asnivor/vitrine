// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa mia/Database/Super Famicom Boards.bml, ares/sfc/memory/ (where everything lies)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/snes/header.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::snes {

// What is in the console's cartridge slot: the ROM and the RAM in their places. It answers wherever the console's own
// memory and registers don't.
class Cartridge {
public:
  static constexpr std::size_t kSmallest = 0x8000;
  static constexpr std::size_t kLargest = 0x1000000;

  Cartridge();

  // An empty image takes it out.
  void insert(std::span<const std::uint8_t> image);
  void power_on();

  [[nodiscard]] bool is_there() const { return !rom_.empty(); }
  [[nodiscard]] const Header& header() const { return header_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  // The part that a battery keeps.
  [[nodiscard]] std::span<std::uint8_t> kept() { return header_.battery ? std::span(ram_) : std::span<std::uint8_t>(); }

  [[nodiscard]] std::uint8_t read(std::uint32_t address, std::uint8_t open) const {
    const Page& page = pages_[address / kPageSize];
    return page.bytes != nullptr ? page.bytes[address & page.mask] : open;
  }
  void write(std::uint32_t address, std::uint8_t value) {
    const Page& page = pages_[address / kPageSize];
    if (page.writable) {
      page.bytes[address & page.mask] = value;
    }
  }
  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const { return read(address, 0xFF); }

  // The interrupt line, which some chips use.
  [[nodiscard]] bool interrupts() const { return false; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPageSize = 0x2000;
  static constexpr std::size_t kPages = 0x1000000 / kPageSize;

  struct Page {
    std::uint8_t* bytes = nullptr;
    std::uint16_t mask = 0;
    bool writable = false;
  };
  // Some banks, and in each of them the addresses from `low` up to `high`.
  struct Range {
    unsigned first;
    unsigned last;
    unsigned low;
    unsigned high;
  };

  // The address lines in `left_out` don't go to the memory; it begins at `base`.
  void map(std::span<std::uint8_t> memory, bool writable, Range range, std::uint32_t left_out, std::size_t base = 0);
  // The same in the banks from 80h on.
  void map_twice(std::span<std::uint8_t> memory, bool writable, Range range, std::uint32_t left_out);
  void lay_out();
  void lay_out_ram();

  Header header_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::array<Page, kPages> pages_{};
};

// Where an address ends up in a memory whose size isn't a power of two: each of its parts is there over and over.
[[nodiscard]] std::size_t mirrored(std::size_t address, std::size_t size);

} // namespace vitrine::cores::snes

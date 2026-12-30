// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/devices/bus/odyssey2/rom.cpp, rally.cpp, 4in1.cpp, ktaa.cpp and hash/videopac.xml
// Modifications: Copyright (C) 2026 Vitrine contributors.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::odyssey2 {

// Port 1's lines, as the console and what is in its slot use them.
inline constexpr std::uint8_t kBankLines = 0x03;
inline constexpr std::uint8_t kSelectKeys = 0x04;    // low: the keyboard and the sticks
inline constexpr std::uint8_t kSelectVideo = 0x08;   // low: the 8244
inline constexpr std::uint8_t kSelectRam = 0x10;     // low: the RAM, and most of what a cartridge has besides ROM
inline constexpr std::uint8_t kSelectOverlay = 0x20; // low: the EF9341
inline constexpr std::uint8_t kNoWrites = 0x40;      // high: neither writes nor reads of the 8244
inline constexpr std::uint8_t kDim = 0x80;           // low: the bright half of the colours

// A cartridge, and the 8048's 4K of program with the console's own first in it.
class Cartridge {
public:
  static constexpr std::size_t kLargest = 0x4000;
  static constexpr std::size_t kProgram = 0x1000;
  static constexpr std::size_t kBios = 0x400;

  // Throws if it is no cartridge.
  static void check(std::span<const std::uint8_t> image);

  void set_bios(std::span<const std::uint8_t> bios);
  void insert(std::span<const std::uint8_t> image);
  void reset();

  void port1(std::uint8_t value) { control_ = value; }
  void port2(std::uint8_t value) { page_ = value & 0x0F; }
  void write(std::uint8_t address, std::uint8_t value);
  // What the data memory's addresses read from it, if it answers.
  [[nodiscard]] std::optional<std::uint8_t> read(std::uint8_t address) const;

  // The 4K that the CPU has now.
  [[nodiscard]] std::span<const std::uint8_t> program() const;
  [[nodiscard]] std::span<std::uint8_t> image() { return image_; }
  // Pin B, by which it says that it knows the Videopac+'s second picture.
  [[nodiscard]] bool for_plus() const { return for_plus_; }
  [[nodiscard]] std::uint32_t checksum() const { return checksum_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Kind : std::uint8_t {
    Plain,   // banks of 2K by P10 and P11
    Latched, // banks of 2K by a latch, which P10 overrides with the last
    Linear,  // 4K, of which the first is data
    Three    // banks of 3K
  };
  static constexpr std::size_t kBank = 0x800;
  static constexpr std::size_t kMostBanks = 8;

  void build(std::size_t bank, std::size_t low, std::size_t high);

  Kind kind_ = Kind::Plain;
  std::vector<std::uint8_t> image_ = std::vector<std::uint8_t>(kLargest, std::uint8_t{0xFF});
  std::array<std::uint8_t, kBios> bios_{};
  std::array<std::array<std::uint8_t, kProgram>, kMostBanks> banks_{};
  std::uint32_t checksum_ = 0;
  bool for_plus_ = false;
  std::uint8_t control_ = 0xFF;
  std::uint8_t latch_ = 0;
  std::uint8_t page_ = 0x0F;
};

} // namespace vitrine::cores::odyssey2

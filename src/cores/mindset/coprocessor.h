// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/misc/mindset.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::cores::mindset {

// The Mindset's graphics coprocessor, which copies blocks of pixels: it finds its orders in memory, shifts and masks
// the source, combines it with what is there in one of eight ways and may leave out the pixels that are 0. Words are
// the other way round than the CPU's, as the display shows them.
class Coprocessor {
public:
  static constexpr std::uint32_t kVideoStart = 0xB8000;
  static constexpr std::uint32_t kStatus = 0xBFD74;

  Coprocessor(std::span<std::uint8_t> ram, std::span<std::uint8_t> video, std::span<const std::uint8_t> rom)
      : ram_(ram), video_(video), rom_(rom) {}

  // Port 8300h: does what the orders at BFD76h say, and returns how many words it moved to and from the memory.
  int start();

private:
  [[nodiscard]] std::uint16_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint16_t value);

  void fill(std::uint16_t source_segment, std::uint16_t source, std::uint16_t segment, std::uint16_t address,
            int words);
  void copy(std::uint32_t packet, std::uint16_t mode);
  void copy_words(std::uint32_t packet);

  std::span<std::uint8_t> ram_;
  std::span<std::uint8_t> video_;
  std::span<const std::uint8_t> rom_;
  int accesses_ = 0;
};

} // namespace vitrine::cores::mindset

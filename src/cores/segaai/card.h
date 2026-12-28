// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0 src/devices/bus/segaai/rom.cpp (the 256K card's banks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::segaai {

// A software card, in the 128K at A0000. One of 128K or less is simply there. A 256K one has its first 16K at A0000,
// two banks of 16K after it that the program chooses, and all that again at B0000.
class Card {
public:
  static constexpr std::size_t kWindow = 0x20000;
  static constexpr std::size_t kLargest = 0x40000;
  static constexpr std::size_t kSmallest = 0x4000;

  // The cards all begin with the same four bytes, which the ROM looks for.
  [[nodiscard]] static bool is_card(std::span<const std::uint8_t> image);

  // An empty image takes it out.
  void insert(std::span<const std::uint8_t> image) { rom_.assign(image.begin(), image.end()); }
  void reset() { banks_ = {}; }

  // Offsets into the window.
  [[nodiscard]] std::uint8_t read(std::size_t offset) const;
  void write(std::size_t offset, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kBank = 0x4000;

  [[nodiscard]] bool banked() const { return rom_.size() > kWindow; }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 2> banks_{};
};

} // namespace vitrine::cores::segaai

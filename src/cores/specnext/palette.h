// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::specnext {

// The Next's eight palettes of 256 colours, two for each layer, of three bits each of red, green and blue. Registers
// &40, &41, &43 and &44 fill them; the numbers of the palettes are those that &43 selects by.
class Palette {
public:
  static constexpr int kUla = 0;
  static constexpr int kLayer2 = 1;
  static constexpr int kSprites = 2;
  static constexpr int kTiles = 3;
  static constexpr int kSecond = 4; // added for a layer's second palette

  static constexpr std::uint16_t kColourMask = 0x1FF;
  static constexpr std::uint16_t kPriority = 0x200; // Layer 2: in front of everything

  void reset() {
    for (auto& palette : colours_) {
      palette.fill(0);
    }
  }

  [[nodiscard]] std::uint16_t get(int palette, int index) const { return colours_[at(palette)][entry(index)]; }
  void set(int palette, int index, std::uint16_t colour) { colours_[at(palette)][entry(index)] = colour; }
  [[nodiscard]] const std::uint16_t* row(int palette) const { return colours_[at(palette)].data(); }

  // Eight bits, RRRGGGBB: the ninth, blue's lowest, is set if either of the other two is.
  [[nodiscard]] static constexpr std::uint16_t widen(std::uint8_t colour) {
    return static_cast<std::uint16_t>((colour << 1) | ((colour & 3) != 0 ? 1 : 0));
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("palette", 1, [&] {
      for (auto& palette : colours_) {
        archive.sync_array("colours", std::span(palette));
      }
    });
  }

private:
  static constexpr std::size_t at(int palette) { return static_cast<std::size_t>(palette & 7); }
  static constexpr std::size_t entry(int index) { return static_cast<std::size_t>(index & 0xFF); }

  std::array<std::array<std::uint16_t, 256>, 8> colours_{};
};

} // namespace vitrine::cores::specnext

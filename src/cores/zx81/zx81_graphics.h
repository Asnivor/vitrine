// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::zx81 {

// The boards that change the ZX81's picture: RAM at &2000 for characters of the user's own, Quicksilva's Character Board,
// and the colours of Paul Farrow's Chroma 81 (docs/zx81.md, "Pictures"). They share the Chroma's extra 16K:
//   &0000-&03FF  the colours of each character's lines, &C000 to the processor
//   &0400-&07FF  the Character Board's, &8400
//   &2000-&3FFF  the RAM at &2000 and its echo at &A000
// and with the Chroma fitted all of it is at &C000-&FFFF.
class PictureBoards {
public:
  enum class LowRam : std::uint8_t { None, Characters64, Characters128 };
  struct Fitted {
    LowRam low_ram = LowRam::None;
    bool character_board = false;
    bool chroma = false;
  };

  static constexpr std::size_t kColorTableBytes = 1024;
  static constexpr std::size_t kCharacterBytes = 1024;
  static constexpr std::uint16_t kChromaPort = 0x7FEF;
  static constexpr int kColors = 16;

  void fit(const Fitted& fitted);
  [[nodiscard]] bool any() const { return any_; }
  [[nodiscard]] const Fitted& fitted() const { return fitted_; }

  // The power switch clears the RAM; the reset key only puts the colours out, whose table stays.
  void power_on();
  void reset();

  // where in the 16K the processor's address is, or -1. `large_ram`: a RAM pack fills &8000-&BFFF.
  [[nodiscard]] int offset(std::uint16_t address, bool large_ram) const {
    if (fitted_.low_ram != LowRam::None && ((address & 0xE000) == 0x2000 || (!large_ram && (address & 0xE000) == 0xA000))) {
      return kLowRam | (address & 0x1FFF);
    }
    if (fitted_.character_board && (address & 0xFC00) == 0x8400) {
      return kCharacterBoard | (address & 0x03FF);
    }
    if (fitted_.chroma && address >= 0xC000) {
      return address & 0x3FFF;
    }
    return -1;
  }
  [[nodiscard]] std::uint8_t read(int offset) const { return ram_[static_cast<std::size_t>(offset)]; }
  void write(int offset, std::uint8_t value) { ram_[static_cast<std::size_t>(offset)] = value; }

  // Where the boards take the picture of display byte `code` from for I (below &40), or -1 for the ROM's.
  [[nodiscard]] int bitmap(std::uint8_t i, std::uint8_t code, int row) const {
    const int line = (code & 0x3F) * 8 + row;
    const int inverse = (code & 0x80) != 0 ? 0x200 : 0;
    if (fitted_.low_ram != LowRam::None && (i & 0xE0) == 0x20) {
      // An odd I asks for the 128 characters: the inverse 64 have pictures of their own above the others.
      const bool all = fitted_.low_ram == LowRam::Characters128 && (i & 1) != 0;
      return kLowRam | (((i & 0x1E) << 8) + line + (all ? inverse : 0));
    }
    if (fitted_.character_board && (i & 0xFE) == 0x1E) {
      return kCharacterBoard | (line + inverse);
    }
    return -1;
  }

  void write_port(std::uint8_t value);
  [[nodiscard]] bool colors_on() const { return colors_on_; }
  [[nodiscard]] std::uint8_t border() const { return border_; }
  // The colours of the display byte `code` at `address`: ink in bits 0-3, paper in bits 4-7.
  [[nodiscard]] std::uint8_t attribute(std::uint16_t address, std::uint8_t code, int row) const {
    return attribute_file_ ? ram_[address & 0x3FFF]
                           : ram_[static_cast<std::size_t>((((code & 0x80) >> 1) | (code & 0x3F)) * 8 + row)];
  }

  // Tables from a file (EightyOne's .col and .chr): the colours also turn themselves on.
  void put_colors(std::span<const std::uint8_t> table, std::uint8_t border);
  void put_characters(std::span<const std::uint8_t> bitmaps);

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr int kCharacterBoard = 0x0400;
  static constexpr int kLowRam = 0x2000;

  Fitted fitted_;
  bool any_ = false;
  std::array<std::uint8_t, 0x4000> ram_{};
  bool colors_on_ = false;
  bool attribute_file_ = false;
  std::uint8_t border_ = 0x0F;
};

// The Chroma's sixteen colours: blue, red and green in bits 0 to 2, and bit 3 bright. The dull ones have 69% of the level.
inline constexpr std::array<std::uint32_t, PictureBoards::kColors> kChromaColors = [] {
  std::array<std::uint32_t, PictureBoards::kColors> colors{};
  for (std::uint32_t i = 0; i < colors.size(); ++i) {
    const std::uint32_t level = (i & 8) != 0 ? 0xFF : 0xB0;
    colors[i] = 0xFF000000 | ((i & 2) != 0 ? level << 16 : 0) | ((i & 4) != 0 ? level << 8 : 0) | ((i & 1) != 0 ? level : 0);
  }
  return colors;
}();

// A .col file: the colours of the 128 characters' lines, and the border's.
struct ColorFile {
  std::array<std::uint8_t, PictureBoards::kColorTableBytes> table{};
  std::uint8_t border = 0x0F;
};
[[nodiscard]] bool is_color_file(std::span<const std::uint8_t> image);
[[nodiscard]] ColorFile read_color_file(std::span<const std::uint8_t> image);

// A .chr file: pictures for some of the 128 characters, over those of `font`, the ROM's 64.
[[nodiscard]] bool is_character_file(std::span<const std::uint8_t> image);
[[nodiscard]] std::array<std::uint8_t, PictureBoards::kCharacterBytes>
read_character_file(std::span<const std::uint8_t> image, std::span<const std::uint8_t> font);

} // namespace vitrine::cores::zx81

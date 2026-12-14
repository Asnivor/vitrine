// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::cgenie {

// The Colour Genie's display, built round the HD6845S: a 40-column text mode (8 x 8 characters from
// the character ROM or the 1K font RAM, each cell's ink from the 1K colour RAM) and a 160 x 96
// four-colour graphics mode in which each byte is four 2-bit pixels. The whole 384 x 256-dot field
// is the background colour; the display sits in the middle of it, so the border is the background.
class Video {
public:
  enum class Model { Europe, NewZealand };

  explicit Video(Model model) : model_(model) {}

  static constexpr int kVisibleWidth = 384;  // 48 characters of 8 dots
  static constexpr int kVisibleHeight = 256; // 32 character rows
  static constexpr std::uint8_t kDarkPurpleBackgroundBit = 0x04;
  static constexpr std::uint8_t kBackgroundSelectMask = 0x03;

  // The 16-colour palette (MAME's, from the RGB values measured for the European and New Zealand
  // machines) and the five background colours the control port selects.
  [[nodiscard]] std::uint32_t palette_colour(int index) const;
  static std::uint32_t background_colour(int index);
  // The control port's bits 2 and 6-7 choose the background.
  [[nodiscard]] std::uint32_t background(std::uint8_t control) const {
    return (control & kDarkPurpleBackgroundBit) != 0
               ? background_colour(4)
               : background_colour((control >> 6) & kBackgroundSelectMask);
  }

  // Draws the field into `out` (kVisibleWidth x kVisibleHeight, 0xAARRGGBB), from the video RAM
  // (the machine's RAM at &4000: addresses are offsets into it), the colour RAM, the font RAM, the
  // character ROM and the control port's byte. `regs` are the CRTC's R0-R15; `fields` counts the
  // fields the CRTC has seen (for the cursor's blink).
  void render(std::span<const std::uint8_t> ram, std::span<const std::uint8_t> colour_ram,
              std::span<const std::uint8_t> font_ram, std::span<const std::uint8_t> char_rom, std::uint8_t control,
              const std::array<std::uint8_t, 16>& regs, std::uint64_t fields, std::uint32_t* out) const;

private:
  Model model_;
};

} // namespace vitrine::cores::cgenie

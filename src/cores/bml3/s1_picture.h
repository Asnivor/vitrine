// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::bml3 {

// What the S1 has of its own to show: 4K of characters, each with its colour, over three planes of 320x200 or 640x200
// dots whose eight colours are picked from sixteen. Written from what the S1's ROM does with the registers.
class S1Picture {
public:
  static constexpr std::size_t kTextSize = 0x1000;
  static constexpr std::size_t kPlaneSize = 0x4000;
  static constexpr std::size_t kPlanes = 3; // blue, red and green, when the palette is the ROM's
  static constexpr int kDots = 8;           // in one of the CRTC's characters
  using Dots = std::array<std::uint32_t, kDots>;

  // Bits 2, 1 and 0 are green, red and blue, and bit 3 makes them brighter. How bright either is on Hitachi's monitor
  // is an estimate.
  [[nodiscard]] static constexpr std::uint32_t colour_of(int value) {
    const bool bright = (value & 8) != 0;
    const std::uint32_t on = bright ? 0xFF : 0xAA;
    const std::uint32_t off = value == 8 ? 0x55 : 0x00;
    const std::uint32_t red = (value & 2) != 0 ? on : off;
    const std::uint32_t green = (value & 4) != 0 ? on : off;
    const std::uint32_t blue = (value & 1) != 0 ? on : off;
    return 0xFF000000 | red << 16 | green << 8 | blue;
  }

  void power_on();
  void reset();

  // ---- the processor's side ----
  // While writes go through the kept bytes, a read keeps those of the three planes.
  [[nodiscard]] std::uint8_t read_planes(std::size_t address);
  [[nodiscard]] std::uint8_t peek_planes(std::size_t address) const;
  void write_planes(std::size_t address, std::uint8_t value);
  // The registers from EFE20 to EFE2F.
  [[nodiscard]] std::uint8_t read_register(int number) const;
  void write_register(int number, std::uint8_t value);

  // ---- the picture's side ----
  // 80 characters in a row. The CRTC counts 80 in either case.
  [[nodiscard]] bool wide_text() const { return (registers_[kMode] & kWideText) != 0; }
  // The planes' dots at the CRTC's address, in a row's line.
  [[nodiscard]] Dots dots(int address, int line) const;

  void sync_state(emu::StateArchive& archive);

  std::array<std::uint8_t, kTextSize> text{};
  std::array<std::uint8_t, kTextSize> text_colours{};
  std::array<std::array<std::uint8_t, kPlaneSize>, kPlanes> planes{};

private:
  static constexpr std::size_t kRegisters = 16;
  static constexpr std::size_t kWriting = 0x0;  // bit 7: a byte written is a mask; bits 0-2 the colour it lets through
  static constexpr std::size_t kSelected = 0x1; // the planes a write reaches; bit 3: through the kept bytes
  static constexpr std::size_t kShown = 0x3;    // bits 5-7 the planes shown, bit 1 the second page of 320x200
  static constexpr std::size_t kMode = 0x4;
  static constexpr std::size_t kKept = 0x5; // the three bytes
  static constexpr std::size_t kPalette = 0x8;
  static constexpr std::uint8_t kWideText = 0x04; // of the mode
  static constexpr std::uint8_t kFineDots = 0x02;

  std::array<std::uint8_t, kRegisters> registers_{};
};

} // namespace vitrine::cores::bml3

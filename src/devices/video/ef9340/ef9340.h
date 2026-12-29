// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/devices/video/ef9340_1.cpp, and src/mame/philips/odyssey2.cpp (how the RAM of
// characters is wired) Modifications: Copyright (C) 2026 Vitrine contributors.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// Thomson's EF9340 and EF9341, a display of 40 characters by 24 rows and one of service: see README.md.
class Ef9340 {
public:
  static constexpr int kColumns = 40;
  static constexpr int kCharacterWidth = 8;
  static constexpr int kWidth = kColumns * kCharacterWidth;
  static constexpr std::size_t kCharacterRom = 2560;
  static constexpr std::uint8_t kSolid = 8; // in a dot, beside the colour: not transparent

  explicit Ef9340(std::vector<std::uint8_t> characters);

  void reset();
  void write(bool command, bool second, std::uint8_t value);
  std::uint8_t read(bool command, bool second);

  // Each field, for what blinks.
  void begin_field();
  // A line of the display, counted from its first: colours, red 1, green 2, blue 4, and kSolid.
  void draw_line(int line, std::span<std::uint8_t, kWidth> dots);

  [[nodiscard]] std::span<std::uint8_t> characters() { return codes_; }
  [[nodiscard]] std::span<std::uint8_t> attributes() { return attributes_; }
  [[nodiscard]] std::span<std::uint8_t> shapes() { return external_; }

  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  static constexpr std::size_t kPage = 0x400;
  static constexpr int kSlices = 10;
  static constexpr int kRows = 24;

  void command(std::uint8_t code);
  void access(bool writes);
  void advance();
  void next_slice();
  [[nodiscard]] static std::size_t place(int x, int y);
  [[nodiscard]] static std::size_t external_place(std::uint8_t attribute, std::uint8_t code, int slice);
  [[nodiscard]] std::uint8_t shape(std::uint8_t attribute, std::uint8_t code, int slice) const;
  void draw_row(int row, int slice, std::span<std::uint8_t, kWidth> dots);

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kPage> attributes_{};
  std::array<std::uint8_t, kPage> codes_{};
  std::array<std::uint8_t, 0x800> external_{};

  std::uint8_t a_ = 0; // the two bytes between the CPU and the memory
  std::uint8_t b_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  std::uint8_t mode_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t origin_ = 0;
  std::uint8_t blink_count_ = 0;
  bool blink_ = false;
  bool lower_half_ = false; // of characters of double height
  bool tall_ = false;       // some in this row
};

} // namespace vitrine::devices

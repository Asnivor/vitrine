// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/devices/bus/svi3x8/slot/sv806.cpp (GPL-2.0-or-later, Dirk Best), at
// 288da95835b7009341a63ec1a91bc0dd67db3f00: the ports, where the picture memory answers, and how a dot row is found.

#pragma once

#include "cores/shared/text_crtc.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::svi {

// The SV-806: 80 columns of text on a monitor of its own. A 6845 at ports &50 (register) and &51 (data), 2K of picture
// memory that answers from &F000 while bit 0 of port &58 is set, and a 4K character ROM.
class TextCard {
public:
  static constexpr int kWidth = 704;
  static constexpr int kHeight = 240;
  static constexpr std::size_t kRomSize = 0x1000;

  // The ROM has 16 lines for each of 256 characters.
  explicit TextCard(std::vector<std::uint8_t> characters);

  void power_on();
  void reset();

  [[nodiscard]] static bool has_port(std::uint8_t port) { return port == 0x50 || port == 0x51 || port == 0x58; }
  void write_port(std::uint8_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) const { return port == 0x51 ? crtc_.read() : 0xFF; }

  [[nodiscard]] bool answers(std::uint16_t address) const { return memory_on_ && address >= 0xF000; }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const { return memory_[address & 0x7FF]; }
  void write(std::uint16_t address, std::uint8_t value) { memory_[address & 0x7FF] = value; }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  // Whether a program has set the 6845 up, so that there is a picture.
  [[nodiscard]] bool programmed() const { return crtc_.columns() > 0 && crtc_.rows() > 0; }
  void set_colour(std::uint32_t lit) { lit_ = lit; }
  // Draws a frame, if `draw`, and counts it for the cursor's blink.
  void end_frame(bool draw);
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  std::vector<std::uint8_t> characters_;
  std::array<std::uint8_t, 0x800> memory_{};
  TextCrtc crtc_;
  bool memory_on_ = false;
  std::uint32_t lit_ = 0xFF33FF66;
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::svi

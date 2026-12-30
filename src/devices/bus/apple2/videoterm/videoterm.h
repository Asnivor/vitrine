// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Videx's Videoterm, an 80-column display on a card for the Apple II's slot 3 (README.md).
class Videoterm {
public:
  static constexpr std::size_t kRomBytes = 0x400;
  static constexpr std::size_t kFontBytes = 0x800;
  // 240 lines, and as much of each as a television shows of the Apple's.
  static constexpr int kWidth = 916;
  static constexpr int kHeight = 240;

  // The program, of which only the first 1K is used, and the characters.
  Videoterm(std::vector<std::uint8_t> rom, std::vector<std::uint8_t> font);

  void reset();

  // The sixteen ports, whose addresses also choose which 512 bytes of the 2K are at $CC00. -1: nothing answers.
  [[nodiscard]] int peek_port(unsigned port) const;
  int read_port(unsigned port);
  void write_port(unsigned port, std::uint8_t value);

  // The slot's page, where any access puts the card at $C800, and $CFFF, where one takes it away.
  [[nodiscard]] std::uint8_t page(std::uint8_t offset) const { return rom_[0x300U + offset]; }
  void open() { open_ = true; }
  void close() { open_ = false; }

  // $C800 to $CFFF, by the offset. -1: nothing answers.
  [[nodiscard]] int peek_expansion(unsigned offset) const;
  void write_expansion(unsigned offset, std::uint8_t value);

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  // Counts the cursor's blinking, and draws.
  void end_frame(bool draw, std::uint32_t colour);
  [[nodiscard]] emu::VideoView view() const { return {image_.data(), kWidth, kHeight, kWidth, 644, 480}; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kExpansionRam = 0x400;
  static constexpr unsigned kWindow = 0x200;

  [[nodiscard]] std::size_t ram_at(unsigned offset) const { return bank_ * std::size_t{kWindow} + (offset & 0x1FF); }
  [[nodiscard]] bool cursor_shows() const;
  void draw_screen(std::uint32_t colour);

  std::vector<std::uint8_t> rom_, font_;
  std::array<std::uint8_t, 0x800> ram_{};
  std::array<std::uint8_t, 32> crtc_{};
  std::uint8_t crtc_index_ = 0;
  std::uint8_t bank_ = 0;
  std::uint8_t frames_ = 0;
  bool open_ = false;
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> image_{};
};

} // namespace vitrine::devices

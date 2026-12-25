// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"
#include "cores/shared/text_crtc.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::qx10 {

// The QX-16's "video emulation board": a 6845 with 16K that MS-DOS programs find where IBM's cards are, as a colour
// card at B8000 or a monochrome one at B0000. On Epson's monitor of 400 lines its characters have 16 lines, and each
// line of a picture of 200 is drawn twice; on an IBM colour monitor they have 8.
class EmulationBoard {
public:
  static constexpr int kWidth = 640;
  static constexpr int kHeight = 400;
  static constexpr std::size_t kFontSize = 0x2000;
  static constexpr std::size_t kMemorySize = 0x4000;
  static constexpr int kFirstPort = 0x3B0;
  static constexpr int kLastPort = 0x3DF;

  // `colour_monitor`: an IBM one; otherwise Epson's own, which shows colours as shades.
  EmulationBoard(bool colour_monitor, std::vector<std::uint8_t> font);

  void reset();
  // Ports 3B0 to 3DF. Times are the Z80's cycles.
  [[nodiscard]] std::uint8_t read(int port, std::int64_t time) const;
  void write(int port, std::uint8_t value);

  // Up to `time`; true when a picture has been finished.
  bool run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_line_at() const { return next_line_at_; }
  // The monitor is switched to this board, away from the uPD7220.
  [[nodiscard]] bool shown() const { return shown_; }

  // kWidth by kHeight, without a border.
  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  [[nodiscard]] std::uint32_t border() const;
  [[nodiscard]] Rational refresh_rate() const;
  void set_phosphor(std::uint32_t bright);

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  void sync_state(emu::StateArchive& archive);

private:
  using Ink = std::array<std::uint32_t, 16>;

  [[nodiscard]] int dots_per_line() const;
  [[nodiscard]] int frame_lines() const;
  void start_line();
  void draw_line(int y);
  void draw_text(std::span<std::uint32_t> out, int row, int line) const;
  void draw_image(std::span<std::uint32_t> out, int row, int line) const;
  [[nodiscard]] std::uint8_t glyph(std::uint8_t character, int line) const;
  [[nodiscard]] bool monochrome_card() const { return monochrome_card_; }

  bool colour_monitor_;
  std::vector<std::uint8_t> font_;
  std::array<std::uint8_t, kMemorySize> memory_{};
  std::vector<std::uint32_t> pixels_;
  Ink ink_{};

  TextCrtc crtc_;
  std::uint8_t mode_ = 0;    // port 3D8 or 3B8
  std::uint8_t palette_ = 0; // port 3D9
  std::uint8_t lines_ = 0;   // port 3CE: for which monitor the pictures are
  bool shown_ = false;
  bool monochrome_card_ = false; // the last mode was set through port 3B8

  int line_ = 0;
  std::int64_t line_at_ = 0;
  std::int64_t next_line_at_ = 0;
  std::int64_t line_fraction_ = 0;
  std::uint32_t fields_ = 0;
  bool frame_done_ = false;
};

} // namespace vitrine::cores::qx10

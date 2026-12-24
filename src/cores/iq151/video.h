// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/iq151/timing.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::iq151 {

// The picture: a text module, VIDEO 32 or VIDEO 64, and over it the GRAFIK module's dots. Each makes its own video
// signal, and the main board joins them.
class Video {
public:
  // `font` as its EPROM holds it: 1K for VIDEO 32, 2K for VIDEO 64.
  Video(bool wide, bool graphics, std::span<const std::uint8_t> font);

  [[nodiscard]] bool wide() const { return wide_; }
  [[nodiscard]] bool graphics() const { return graphics_; }

  void power_on();
  void reset();
  void begin_frame() { next_line_ = 0; }
  // Draws every line whose picture has begun by `clock`, counted from the frame's start.
  void draw_until(int clock);

  [[nodiscard]] std::span<std::uint8_t> text() { return text_; }
  [[nodiscard]] std::span<std::uint8_t> dots() { return dots_; }

  // VIDEO 64: whether its codes for characters of double width work.
  void allow_double_width(bool on) { double_width_ = on; }

  // ---- GRAFIK ----
  void set_column(int value) { column_ = value & 0x3F; }
  void set_row(int value) { row_ = value & 0xFF; }
  void set_control(std::uint8_t value) { control_ = value; }
  [[nodiscard]] bool selected() const { return (control_ & kSelect) != 0; }
  // Whether an access has to wait until the picture isn't being drawn.
  [[nodiscard]] bool picture_first() const { return (control_ & kPictureFirst) != 0; }
  [[nodiscard]] std::uint8_t read_dots() const;
  void write_dots(std::uint8_t value);

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  // GRAFIK's control bits.
  static constexpr std::uint8_t kWholeByte = 0x01;
  static constexpr std::uint8_t kPenUp = 0x02;
  static constexpr std::uint8_t kPictureFirst = 0x04;
  static constexpr std::uint8_t kShown = 0x08;
  static constexpr std::uint8_t kSelect = 0x80;

  void draw_line(int line);
  void draw_narrow_text(std::uint32_t* out, int line) const;
  void draw_wide_text(std::uint32_t* out, int line) const;
  void draw_dots(std::uint32_t* out, int line) const;
  // `width` framebuffer pixels for each of a cell's dots, the highest of `count` bits first.
  static std::uint32_t* put(std::uint32_t* out, int bits, int count, int width);
  [[nodiscard]] std::size_t dot_address() const { return static_cast<std::size_t>(row_ * 64 + column_); }

  const bool wide_;
  const bool graphics_;
  int text_scale_; // framebuffer pixels to a dot of the text, and of GRAFIK
  int dot_scale_;
  int width_; // the framebuffer's
  int left_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> text_;
  std::vector<std::uint8_t> dots_;
  std::vector<std::uint32_t> framebuffer_;
  int next_line_ = 0;
  bool double_width_ = false;
  int column_ = 0;
  int row_ = 0;
  std::uint8_t control_ = 0;
};

} // namespace vitrine::cores::iq151

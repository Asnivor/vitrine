// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/mcd212.h, Copyright (c) Ryan Holtz

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Motorola's MCD212, the video chip of the CD-i players: it shares two memories of 512K with the processor and makes
// out of each a plane of the picture, which it lays over the other. What a plane shows is told by two lists in its
// memory: the ICA, gone through before each picture, and the DCA, 64 bytes after each line. See README.md.
class Mcd212 {
public:
  static constexpr std::size_t kPlaneSize = 0x80000;
  static constexpr int kLineClocks = 960; // of the processor's clock, which is a dot of the finest picture
  static constexpr int kWidth = 768;
  static constexpr int kPalLines = 312;
  static constexpr int kNtscLines = 262;
  static constexpr int kMostHeight = 280;

  using Plane = std::span<std::uint8_t, kPlaneSize>;

  Mcd212(Plane first, Plane second);

  void reset();

  // The registers at 4FFFE0h to 4FFFFFh, by the offset from there. `mask` tells which bytes are written.
  [[nodiscard]] std::uint16_t read(std::uint32_t offset);
  [[nodiscard]] std::uint16_t peek(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);

  // A line's beginning, where the picture's lists start at line 0 and a visible line is drawn, and its dot 784, where
  // the list of the next line is read.
  void begin_line(int line);
  void end_line(int line);

  [[nodiscard]] int lines() const { return is_ntsc() ? kNtscLines : kPalLines; }
  // The lines before the picture.
  [[nodiscard]] int first_line() const { return is_ntsc() ? 22 : 32; }
  [[nodiscard]] int height() const { return lines() - first_line(); }
  [[nodiscard]] bool interlaced() const { return (display_control_[0] & 0x1000) != 0; }
  // The picture: 768 dots in a line, each of its lines twice, or the two fields woven.
  [[nodiscard]] const std::uint32_t* picture() const { return picture_.data(); }

  [[nodiscard]] bool interrupt() const { return (status_[1] & kInterrupts) != 0; }

  // How long the processor waits for a memory, at a line's dot and with the clock since the start.
  [[nodiscard]] int ram_wait(std::size_t plane, int line, int dot, std::int64_t clock) const;
  [[nodiscard]] int rom_wait() const;

  // For an MPEG cartridge: what is to be seen where both planes are transparent, FFh in the top byte where there is
  // any.
  using OutsideLine = std::span<const std::uint32_t>;
  void set_outside_line(OutsideLine line) { outside_ = line; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kInterrupts = 0x06;
  static constexpr std::uint8_t kField = 0x20;
  static constexpr std::uint32_t kTwoMattes = 0x080000;
  static constexpr std::uint32_t kListMask = 0x3FFFFC;

  using Colors = std::array<std::uint32_t, kWidth>;
  using Flags = std::array<bool, kWidth>;

  [[nodiscard]] bool is_ntsc() const { return (display_control_[0] & 0x2000) != 0; }
  [[nodiscard]] bool is_narrow() const { return (display_control_[0] & 0x4000) == 0 || (control_[0] & 2) != 0; }
  [[nodiscard]] int width() const { return is_narrow() ? 720 : kWidth; }
  [[nodiscard]] int side_border() const { return is_narrow() ? 24 : 0; }
  [[nodiscard]] int top_border() const { return !is_ntsc() && (control_[0] & 2) != 0 ? 20 : 0; }
  [[nodiscard]] bool in_picture(int line) const {
    return line >= first_line() + top_border() && line < lines() - top_border();
  }
  [[nodiscard]] unsigned coding(std::size_t plane) const { return coding_method_ >> (plane * 8) & 0xF; }
  [[nodiscard]] unsigned transparent_when(std::size_t plane) const { return transparency_ >> (plane * 8) & 0xF; }

  [[nodiscard]] std::uint8_t byte(std::size_t plane, std::uint32_t address) const {
    return memory_[plane][address & (kPlaneSize - 1)];
  }
  [[nodiscard]] std::uint32_t command(std::size_t plane, std::uint32_t address) const;
  [[nodiscard]] std::uint32_t video_start(std::size_t plane) const {
    return (display_control_[plane] & 0x3FU) << 16 | video_start_[plane];
  }
  void set_video_start(std::size_t plane, std::uint32_t address);
  void set_line_list(std::size_t plane, std::uint32_t address);
  void set_display(std::size_t plane, std::uint32_t value);

  void begin_picture();
  void read_picture_lists();
  bool picture_command(std::size_t plane, std::uint32_t& address);
  void read_line_list(std::size_t plane);
  void common_command(std::size_t plane, std::uint32_t code);
  void set_register(std::size_t plane, unsigned number, std::uint32_t value);
  void set_plane_register(std::size_t plane, unsigned number, std::uint32_t value);
  void work_out_mattes();
  void blink();

  void decode(std::size_t plane);
  void decode_dyuv(std::size_t plane, std::uint32_t address);
  void decode_dots(std::size_t plane, std::uint32_t address);
  [[nodiscard]] std::uint8_t color_index(std::size_t plane, unsigned value) const;
  void mix(std::span<std::uint32_t> out) const;
  void draw_cursor(int line, std::span<std::uint32_t> out) const;
  void draw_line(int line);

  std::array<Plane, 2> memory_;

  std::array<std::uint8_t, 2> status_{};
  std::array<std::uint16_t, 2> control_{};
  std::array<std::uint16_t, 2> display_control_{};
  std::array<std::uint16_t, 2> video_start_{};
  std::array<std::uint16_t, 2> display_decoder_{};
  std::array<std::uint16_t, 2> line_list_start_{};
  std::array<std::uint32_t, 2> line_list_{};
  std::array<std::uint32_t, 256> colors_{};
  std::uint32_t coding_method_ = 0;
  std::uint32_t transparency_ = 0;
  std::uint32_t plane_order_ = 0;
  std::array<std::uint32_t, 2> color_bank_{};
  std::array<std::uint32_t, 2> transparent_color_{};
  std::array<std::uint32_t, 2> mask_color_{};
  std::array<std::uint32_t, 2> dyuv_start_{};
  std::uint32_t cursor_position_ = 0;
  std::uint32_t cursor_control_ = 0;
  std::array<std::uint16_t, 16> cursor_pattern_{};
  std::array<std::uint32_t, 8> matte_{};
  std::uint32_t backdrop_ = 0;
  std::array<std::uint32_t, 2> mosaic_{};
  std::array<std::uint8_t, 2> weight_{}; // at the line's beginning
  std::uint16_t blink_time_ = 0;
  bool blinks_ = false;

  // Worked out of the registers.
  std::array<std::array<std::uint8_t, kWidth>, 2> weights_{};
  std::array<Flags, 2> matte_flags_{};

  std::array<Colors, 2> plane_{};
  std::array<Flags, 2> transparent_{};
  OutsideLine outside_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kMostHeight * 2> picture_{};
};

} // namespace vitrine::devices

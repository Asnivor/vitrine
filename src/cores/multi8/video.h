// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/services.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::multi8 {

// The picture: an HD46505, three planes of 16K for 640x200 dots in eight colours, and a fourth for the text over them.
class Video {
public:
  static constexpr int kDotClockHz = 14'318'180;
  static constexpr int kCharacterDots = 8;
  static constexpr int kLineCharacters = 112;
  static constexpr int kLines = 260;
  static constexpr int kFrameCharacters = kLineCharacters * kLines;
  static constexpr std::size_t kPlaneSize = 0x4000;
  static constexpr std::size_t kPlanes = 4; // blue, red, green, text
  static constexpr std::size_t kFontSize = 0x800;

  Video();

  void write_index(std::uint8_t value) { crtc_.write_index(value); }
  void write_data(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] std::uint8_t read_data() { return static_cast<std::uint8_t>(crtc_.read_data()); }
  // The 8255's port B.
  void set_control(std::uint8_t value) { control_ = value; }
  void set_colour(int index, std::uint8_t value);
  [[nodiscard]] std::uint8_t colour(int index) const { return palette_[static_cast<std::size_t>(index)]; }

  // The planes at &8000, by the four select bits of the 8255's port C, each of them low for a plane that takes part.
  [[nodiscard]] std::uint8_t read(std::uint16_t address, int select) const;
  void write(std::uint16_t address, int select, std::uint8_t value);

  [[nodiscard]] std::span<std::uint8_t, kPlanes * kPlaneSize> memory() { return memory_; }
  [[nodiscard]] std::span<std::uint8_t, kFontSize> font() { return font_; }
  [[nodiscard]] bool vsync() const { return crtc_.vsync(); }

  void power_on();
  void reset();

  // Runs the CRTC to a character of the frame.
  void run_until(int character, bool render) {
    while (character_ < character) {
      run_character(render);
    }
  }
  void end_frame();

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  using Crtc = devices::Crtc6845<Video>;
  friend Crtc;
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*raster*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  void run_character(bool render);
  void draw(std::array<std::uint32_t, kCharacterDots>& dots, bool cursor) const;
  [[nodiscard]] int text_pattern(int address, bool right_half) const;

  Crtc crtc_;
  devices::CrtMonitor monitor_;
  std::array<std::uint8_t, kPlanes * kPlaneSize> memory_{};
  std::array<std::uint8_t, kFontSize> font_{};
  std::array<std::uint8_t, 8> palette_{};
  bool palette_black_ = true; // every colour is black, which chooses the picture without colours
  std::uint8_t control_ = 0;
  std::uint16_t graphics_address_ = 0;
  bool cursor_before_ = false; // the character before was the cursor's
  std::uint8_t blink_ = 0;     // fields
  bool vsync_seen_ = false;
  bool picture_done_ = false; // the frame's picture has been taken from the monitor
  int character_ = 0;         // of the frame
};

} // namespace vitrine::cores::multi8

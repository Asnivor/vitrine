// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::applix {

// The 1616's picture: a 6845 at 1.875 MHz fetches a word for every eight dots, from any 32K of the board's RAM. The
// dots are 640 across in four colours chosen from sixteen, or 320 in sixteen; around them is a border of any colour.
//
// The picture is drawn as the beam goes over a monitor with a fixed window, and shown when the field ends, so programs
// that set the 6845 for other sizes are shown too, as far as they fit.
class Video {
public:
  static constexpr int kCyclesPerCharacter = 4; // of the 68000's clock

  Video();
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  void power_on();
  void reset() { crtc_.reset(); }

  // The next character: `ram` is the board's own, in words.
  void clock(std::span<const std::uint8_t> ram);

  void select_register(std::uint8_t value) { crtc_.write_index(value); }
  void write_register(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] std::uint8_t read_register() { return static_cast<std::uint8_t>(crtc_.read_data()); }

  void set_wide(bool wide) { wide_ = wide; } // 640 across
  // The border's colour in the high half, the picture's 32K in the low one.
  void set_latch(std::uint8_t value) { latch_ = value; }
  void set_palette(std::size_t index, std::uint8_t colour) { palette_[index & 3] = colour & 0x0F; }

  [[nodiscard]] bool vsync() const { return crtc_.vsync(); }
  [[nodiscard]] emu::VideoView view() const;

  void sync_state(emu::StateArchive& archive);

private:
  struct Listener {
    Video* video = nullptr;
    void crtc_hsync_on() { video->start_line(); }
    void crtc_hsync_off() {}
    void crtc_vsync_on() { video->start_field(); }
    void crtc_vsync_off() {}
    void crtc_hsync_final_character() {}
    int crtc_split_address(int /*c4*/, int /*c9*/) { return -1; }
    [[nodiscard]] bool crtc_has_split() const { return false; }
  };

  void start_line();
  void start_field();
  void show();

  Listener listener_;
  devices::Crtc6845<Listener> crtc_;
  std::vector<std::uint8_t> drawing_; // in colour numbers, as the next
  std::vector<std::uint8_t> shown_;
  std::vector<std::uint32_t> pixels_;
  int column_ = 0; // characters since the line's sync began
  int line_ = 0;   // lines since the field's
  bool wide_ = false;
  std::uint8_t latch_ = 0;
  std::array<std::uint8_t, 4> palette_{};
};

} // namespace vitrine::cores::applix

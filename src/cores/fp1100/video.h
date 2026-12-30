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

namespace vitrine::cores::fp1100 {

// The picture: an HD46505S and three planes of 16K, all of it graphics. In 400 lines, interlaced, two of the planes
// hold the lines of one picture without colours.
class Video {
public:
  static constexpr int kClockHz = 15'974'400; // the crystal's, and the dots' of 640 across
  static constexpr int kLineDots = 1024;
  static constexpr int kLines = 261;
  static constexpr int kFrameDots = kLineDots * kLines;
  static constexpr std::size_t kPlaneSize = 0x4000;
  static constexpr std::size_t kPlanes = 3; // blue, red, green

  // The FP-1000 has the first plane only.
  explicit Video(bool one_plane);

  void write_crtc(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_crtc(std::uint16_t address);
  // The second processor's port A.
  void set_control(std::uint8_t value);
  void set_colours(std::uint8_t value) { colours_ = value; }

  [[nodiscard]] std::size_t memory_size() const { return (one_plane_ ? 1 : kPlanes) * kPlaneSize; }

  [[nodiscard]] std::span<std::uint8_t, kPlanes * kPlaneSize> memory() { return memory_; }
  [[nodiscard]] bool hsync() const { return crtc_.hsync(); }

  void power_on();
  void reset();

  // Runs the CRTC to `dot` of the frame.
  void run_until(int dot, bool render) {
    while (dot_ + character_dots() <= dot) {
      run_character(render);
    }
  }
  void end_frame();

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPatternDots = 8;

  using Crtc = devices::Crtc6845<Video>;
  friend Crtc;
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*raster*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  [[nodiscard]] int character_dots() const;
  void run_character(bool render);
  [[nodiscard]] std::uint32_t pixel(int colour) const; // of the border and the cursor
  void draw(std::array<std::uint32_t, kPatternDots>& dots) const;

  bool one_plane_;
  Crtc crtc_;
  devices::CrtMonitor monitor_;
  std::array<std::uint8_t, kPlanes * kPlaneSize> memory_{};
  std::uint8_t control_ = 0;
  std::uint8_t colours_ = 0;
  bool vsync_seen_ = false;
  bool picture_done_ = false; // the frame's picture has been taken from the monitor
  int dot_ = 0;               // of the frame
};

} // namespace vitrine::cores::fp1100

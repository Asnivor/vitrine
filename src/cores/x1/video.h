// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"
#include "emu/core.h"

#include <array>
#include <optional>
#include <vector>

namespace vitrine::cores::x1 {

// X1 HD46505, character and bitmap shifters. The machine clocks one scanline
// at a time and supplies the horizontal phase for CPU accesses to the PCG.
class Video {
public:
  static constexpr int kLines = 262;
  static constexpr int kTurboLines = 416;
  int begin_frame();
  Video(const emu::CoreCreateParams& params, bool turbo);
  void reset(bool power);
  void draw_line(int line, bool render, std::uint64_t frame);
  void end_frame();
  emu::VideoView view() const;
  // The display (a cosmetic setting): the turbo's dual-scan one, or a 15 kHz monitor that shows nothing of the turbo's
  // 24 kHz modes.
  void set_dual_scan(bool dual);
  int status() const;
  void set_width(bool low) { low_resolution_ = low; }
  std::uint8_t read(int port, int dot);
  void write(int port, std::uint8_t value, int dot, bool extended);
  void sync_state(emu::StateArchive& archive);
  std::array<std::uint8_t, 0x1800> text_{}; // attribute, character, turbo kanji
  std::array<std::uint8_t, 0x18000> gram_{};
  std::array<std::uint8_t, 0x1800> pcg_{};

private:
  using Crtc = devices::Crtc6845<Video>;
  friend Crtc;
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) const { return -1; }
  bool crtc_has_split() const { return false; }
  int start() const;
  int pcg_address(int port, int dot) const;
  int pcg_beam_address(int dot) const;
  int chr_address() const;
  int text_address(int port) const;
  int gram_bank() const;
  int kanji_offset() const;
  void raster(std::uint64_t frame);

  bool turbo_;
  bool low_resolution_ = true;
  Crtc crtc_{Crtc::Type::Type0, *this};
  devices::CrtMonitor monitor_;
  std::optional<devices::CrtMonitor> turbo_monitor_;
  bool high_scan_ = false;
  // whether the display takes the scan rate, and its blank while it switches over (a relay) to the other
  devices::MultisyncTimebase timebase_{devices::MonitorScan::x1_dual()};
  std::vector<std::uint32_t> black_; // the picture of a display showing nothing
  std::array<std::uint8_t, 2048> font_{};
  std::array<std::uint8_t, 8192> ank_{};
  std::array<std::uint8_t, 131072> kanji_{};
  std::array<std::uint8_t, 3> palette_{};
  std::array<std::uint32_t, 640> pixels_{};
  int line_ = 0, screen_ = 0, priority_ = 0, clip_ = 0;
  int latch_ = 0, address_ = 0, select_ = 0;
};

} // namespace vitrine::cores::x1

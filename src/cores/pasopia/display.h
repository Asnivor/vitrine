// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::pasopia {

// The eight colours: bit 0 blue, bit 1 red, bit 2 green.
inline constexpr std::array<std::uint32_t, 8> kColours = {0xFF000000u, 0xFF0000FFu, 0xFFFF0000u, 0xFFFF00FFu,
                                                          0xFF00FF00u, 0xFF00FFFFu, 0xFFFFFF00u, 0xFFFFFFFFu};

// What both machines draw with: the 6845 (an HD46505S), whose characters last 8 or 16 periods of the 14.31818 MHz
// video clock, and the monitor. A machine paints each character as the CRTC reaches it.
class Display {
public:
  static constexpr std::int64_t kClockHz = 14'318'180;
  static constexpr int kLineTicks = 912; // what the ROMs program: 114 characters of 8 periods
  static constexpr int kLines = 262;
  static constexpr int kFrameTicks = kLineTicks * kLines;

  static constexpr int kNarrowTicks = 8; // a character of the 80-column mode, a period for each dot
  static constexpr int kWideTicks = 16;  // and of the 40-column mode, two for each

  // The character that the CRTC is on.
  struct Character {
    int address; // MA0 to MA13
    int raster;  // RA0 to RA4
    bool cursor;
  };

  enum class Chip {
    kHd46505s, // the Pasopia 7's
    kMc6845,   // the first Pasopia's: its ROM sets R8 to &F0, which would blank a chip that knows display skew
  };
  explicit Display(Chip chip = Chip::kHd46505s);

  void set_wide_characters(bool wide) { character_ticks_ = wide ? kWideTicks : kNarrowTicks; }

  void write_index(std::uint8_t value) { crtc_.write_index(value); }
  void write_data(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] std::uint8_t read_data() { return static_cast<std::uint8_t>(crtc_.read_data()); }
  [[nodiscard]] bool displaying() const { return crtc_.disptmg(); }
  [[nodiscard]] bool vsync() const { return crtc_.vsync(); }

  void power_on() { crtc_.hard_reset(); }
  void reset() { crtc_.reset(); }

  // Runs the CRTC to `tick` of the frame. `paint` gets each displayed character and the periods it lasts, 8 or 16
  // colours, black until painted.
  template <class Paint>
  void run_until(int tick, bool render, const Paint& paint) {
    while (tick_ + character_ticks_ <= tick) {
      crtc_.clock();
      std::array<std::uint32_t, kWideTicks> colours;
      colours.fill(kColours[0]);
      const auto periods = std::span(colours).first(static_cast<std::size_t>(character_ticks_));
      if (crtc_.disptmg()) {
        paint(Character{crtc_.vma(), crtc_.ra(), crtc_.cudisp()}, periods);
      }
      show(periods, render);
    }
  }
  // Ends the frame at kFrameTicks.
  void end_frame();

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  using Crtc = devices::Crtc6845<Display>;
  friend Crtc;
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*raster*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  void show(std::span<const std::uint32_t> periods, bool render);

  Crtc crtc_;
  devices::CrtMonitor monitor_;
  int character_ticks_ = kWideTicks;
  int tick_ = 0;              // of the frame
  bool vsync_seen_ = false;   // as of the last character
  bool picture_done_ = false; // the frame's picture has been taken from the monitor
};

} // namespace vitrine::cores::pasopia

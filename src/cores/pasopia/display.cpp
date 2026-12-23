// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pasopia/display.h"

namespace vitrine::cores::pasopia {
namespace {

// Where the monitor puts the centre of the line sync, and what it shows. With the ROMs' registers the 640 dots of a
// line begin 144 periods after that centre and end 128 before the next (128 and 144 with 40 columns), and the 200
// lines begin 35 lines after the field sync ends. The first Pasopia's ROM starts them 16 lines sooner.
constexpr int kSyncCentre = 40;
constexpr int kVisibleTicks = 720;
constexpr int kLeftTrim = 144 - kSyncCentre - (kVisibleTicks - 640) / 2;
constexpr int kTopLineVideo7 = 23;
constexpr int kTopLineFirst = 7;
constexpr int kVisibleLines = 224;
constexpr int kRowsPerLine = 2;
// 640 dots and 200 lines fill 4:3 less the borders, as on Toshiba's monitors.
constexpr double kAspect = 1.366;

devices::CrtMonitor::Profile monitor_profile(int top_line) {
  devices::CrtMonitor::Profile profile;
  profile.pixel_hz = static_cast<int>(Display::kClockHz);
  profile.line_pixels = Display::kLineTicks;
  profile.buffer_width = Display::kLineTicks;
  profile.h_pulse_centre = kSyncCentre;
  profile.field_lines = Display::kLines;
  profile.buffer_lines = kRowsPerLine * Display::kLines;
  profile.trim_left = kLeftTrim;
  profile.trim_right = Display::kLineTicks - kLeftTrim - kVisibleTicks;
  profile.trim_top = kRowsPerLine * top_line;
  profile.trim_bottom = kRowsPerLine * (Display::kLines - top_line - kVisibleLines);
  profile.display_aspect = kAspect;
  return profile;
}

} // namespace

Display::Display(Chip chip)
    : crtc_(chip == Chip::kHd46505s ? Crtc::Type::Type0 : Crtc::Type::Type2, *this),
      monitor_(monitor_profile(chip == Chip::kHd46505s ? kTopLineVideo7 : kTopLineFirst)) {}

void Display::show(std::span<const std::uint32_t> periods, bool render) {
  const bool vsync = crtc_.vsync();
  if (vsync && !vsync_seen_ && !picture_done_) {
    // a whole field is on the tube
    monitor_.end_frame();
    picture_done_ = true;
  }
  vsync_seen_ = vsync;
  for (const std::uint32_t colour : periods) {
    monitor_.video_clock(colour, crtc_.hsync(), vsync, render);
  }
  tick_ += static_cast<int>(periods.size());
}

void Display::end_frame() {
  if (!picture_done_) {
    monitor_.end_frame();
  }
  picture_done_ = false;
  tick_ -= kFrameTicks;
}

emu::VideoView Display::view() const {
  return {monitor_.picture().data(),   monitor_.width(), monitor_.height(), monitor_.width(), monitor_.width(),
          monitor_.virtual_height(), kRowsPerLine};
}

void Display::sync_state(emu::StateArchive& archive) {
  archive.section("display", 1, [&] {
    crtc_.sync_state(archive);
    monitor_.sync_state(archive);
    archive.sync("character_ticks", character_ticks_);
    archive.sync("tick", tick_);
    archive.sync("vsync_seen", vsync_seen_);
  });
}

} // namespace vitrine::cores::pasopia

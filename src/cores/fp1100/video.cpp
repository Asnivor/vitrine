// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The registers are as MAME's driver has them (src/mame/casio/fp1100.cpp, BSD-3-Clause, Angelo Salese), the 400 lines
// as the ROM's SCREEN 1 fills the planes.

#include "cores/fp1100/video.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::fp1100 {
namespace {

// Port A.
constexpr std::uint8_t kShowGreen = 0x01;
constexpr std::uint8_t kShowRed = 0x02;
constexpr std::uint8_t kShowBlue = 0x04;
constexpr std::uint8_t kWideDots = 0x08;  // 40 columns
constexpr std::uint8_t kNoColours = 0x10; // for the green monitor: a dot of any plane is lit
constexpr std::uint8_t kClearOnFall = 0x20;

// The colour register, whose colours have blue in bit 0, red in bit 1 and green in bit 2.
constexpr std::uint8_t kColour = 0x07; // of the border
constexpr int kInkShift = 4;           // of the cursor, or with bit 7 of the clearing
constexpr std::uint8_t kInkClears = 0x80;

constexpr int kWhite = 7;

constexpr std::array<std::uint32_t, 8> kPixels = {0xFF000000u, 0xFF0000FFu, 0xFFFF0000u, 0xFFFF00FFu,
                                                  0xFF00FF00u, 0xFF00FFFFu, 0xFFFFFF00u, 0xFFFFFFFFu};

// Where the monitor puts the picture. With the ROM's registers the line's sync lasts 80 dots and the picture's begin
// 176 after it, and the 200 lines begin 34 lines after the field's sync ends: near enough the middle of the tube.
constexpr int kSyncCentre = 40;
constexpr int kVisibleDots = 720;
constexpr int kLeftTrim = 176 - (kVisibleDots - 640) / 2;
constexpr int kTopLine = 22;
constexpr int kVisibleLines = 224;
constexpr int kRowsPerLine = 2;
// A tube shows 840 of these dots across and 242 lines down in 4:3.
constexpr double kAspect = 1.235;

devices::CrtMonitor::Profile monitor_profile() {
  devices::CrtMonitor::Profile profile;
  profile.pixel_hz = Video::kClockHz;
  profile.line_pixels = Video::kLineDots;
  profile.buffer_width = Video::kLineDots;
  profile.h_pulse_centre = kSyncCentre;
  profile.field_lines = Video::kLines;
  profile.buffer_lines = kRowsPerLine * (Video::kLines + 1);
  profile.trim_left = kLeftTrim;
  profile.trim_right = Video::kLineDots - kLeftTrim - kVisibleDots;
  // the monitor draws a field that isn't interlaced one row down: this keeps the two rows of a line together
  profile.trim_top = kRowsPerLine * kTopLine + 1;
  profile.trim_bottom = profile.buffer_lines - kRowsPerLine * (kTopLine + kVisibleLines) - 1;
  profile.display_aspect = kAspect;
  profile.interlace_rows = true;
  return profile;
}

} // namespace

Video::Video(bool one_plane) : one_plane_(one_plane), crtc_(Crtc::Type::Type0, *this), monitor_(monitor_profile()) {}

void Video::power_on() {
  memory_.fill(0);
  colours_ = 0;
  crtc_.hard_reset();
  reset();
}

void Video::reset() {
  control_ = 0;
  crtc_.reset();
}

void Video::write_crtc(std::uint16_t address, std::uint8_t value) {
  if ((address & 1) == 0) {
    crtc_.write_index(value);
  } else {
    crtc_.write_data(value);
  }
}

std::uint8_t Video::read_crtc(std::uint16_t address) {
  return (address & 1) == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(crtc_.read_data());
}

void Video::set_control(std::uint8_t value) {
  if ((control_ & kClearOnFall) != 0 && (value & kClearOnFall) == 0) {
    const int colour = (colours_ & kInkClears) != 0 ? colours_ >> kInkShift & kColour : 0;
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
      const auto fill = static_cast<std::uint8_t>((colour >> plane & 1) != 0 ? 0xFF : 0x00);
      std::fill_n(memory_.begin() + static_cast<std::ptrdiff_t>(plane * kPlaneSize), kPlaneSize, fill);
    }
  }
  control_ = value;
}

int Video::character_dots() const { return (control_ & kWideDots) != 0 ? 2 * kPatternDots : kPatternDots; }

void Video::draw(std::array<std::uint32_t, kPatternDots>& dots) const {
  constexpr int kPlaneRasters = 8;
  const int raster = crtc_.ra();
  const auto at = static_cast<std::size_t>(crtc_.vma() << 3 | (raster & 7)) % kPlaneSize;
  int blue = memory_[at];
  int red = memory_[kPlaneSize + at];
  int green = memory_[2 * kPlaneSize + at];
  if (one_plane_) {
    red = blue;
    green = blue;
  } else if (crtc_.reg(9) >= kPlaneRasters) {
    const int lines = raster < kPlaneRasters ? blue : red;
    blue = lines;
    red = lines;
    green = lines;
  } else {
    blue = (control_ & kShowBlue) != 0 ? blue : 0;
    red = (control_ & kShowRed) != 0 ? red : 0;
    green = (control_ & kShowGreen) != 0 ? green : 0;
    if ((control_ & kNoColours) != 0) {
      const int any = blue | red | green;
      blue = any;
      red = any;
      green = any;
    }
  }
  for (std::size_t dot = 0; dot < dots.size(); ++dot) {
    const int colour = (blue >> dot & 1) | (red >> dot & 1) << 1 | (green >> dot & 1) << 2;
    dots[dot] = kPixels[static_cast<std::size_t>(colour)];
  }
}

std::uint32_t Video::pixel(int colour) const {
  return kPixels[one_plane_ && colour != 0 ? std::size_t{kWhite} : static_cast<std::size_t>(colour)];
}

void Video::run_character(bool render) {
  crtc_.clock();
  std::array<std::uint32_t, kPatternDots> dots;
  if (!crtc_.disptmg()) {
    dots.fill(pixel(colours_ & kColour));
  } else if (!render) {
    dots.fill(kPixels[0]);
  } else if (crtc_.cudisp()) {
    const int colour = (colours_ & kInkClears) != 0 ? kWhite : colours_ >> kInkShift & kColour;
    dots.fill(pixel(colour));
  } else {
    draw(dots);
  }

  const bool vsync = crtc_.vsync();
  if (vsync && !vsync_seen_ && !picture_done_) {
    monitor_.end_frame(); // a whole field is on the tube
    picture_done_ = true;
  }
  vsync_seen_ = vsync;
  const int length = character_dots();
  const int repeat = length / kPatternDots;
  std::array<std::uint32_t, 2 * kPatternDots> wide;
  for (int dot = 0; dot < length; ++dot) {
    wide[static_cast<std::size_t>(dot)] = dots[static_cast<std::size_t>(dot / repeat)];
  }
  monitor_.video_dots(wide.data(), length, crtc_.hsync(), vsync, render);
  dot_ += length;
}

void Video::end_frame() {
  if (!picture_done_) {
    monitor_.end_frame();
  }
  picture_done_ = false;
  dot_ -= kFrameDots;
}

emu::VideoView Video::view() const {
  return {monitor_.picture().data(), monitor_.width(),          monitor_.height(), monitor_.width(),
          monitor_.width(),          monitor_.virtual_height(), kRowsPerLine};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("control", control_);
    archive.sync("colours", colours_);
    archive.sync("vsync_seen", vsync_seen_);
    archive.sync("dot", dot_);
    crtc_.sync_state(archive);
    monitor_.sync_state(archive);
  });
}

} // namespace vitrine::cores::fp1100

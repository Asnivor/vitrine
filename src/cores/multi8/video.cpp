// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The planes, the text's attributes and port B are as MAME's driver has them (src/mame/mitsubishi/multi8.cpp,
// BSD-3-Clause, Angelo Salese), checked against what the ROM writes and photographs of a machine's screen.

#include "cores/multi8/video.h"

#include <algorithm>

namespace vitrine::cores::multi8 {
namespace {

// Port B.
constexpr int kPlanesInWhite = 0x07; // the planes shown when the palette is black, each in white
constexpr std::uint8_t k80Columns = 0x40;
constexpr std::uint8_t kWhiteText = 0x80;

// A character's attributes.
constexpr std::size_t kTextSize = 0x800;
constexpr int kTextColour = 0x07;
constexpr int kSecret = 0x08;
constexpr int kBlink = 0x10;
constexpr int kReverse = 0x20;
constexpr int kFontRows = 8;

constexpr int kWhite = 7;
constexpr std::uint8_t kBlinkFields = 32; // a whole blink; the real one's rate isn't known

constexpr std::array<std::uint32_t, 8> kPixels = {0xFF000000u, 0xFF0000FFu, 0xFFFF0000u, 0xFFFF00FFu,
                                                  0xFF00FF00u, 0xFF00FFFFu, 0xFFFFFF00u, 0xFFFFFFFFu};

// Where the monitor puts the picture. With the ROM's registers the line's sync lasts 64 dots and the picture's begin
// 176 after its start, which is 112 from where the monitor starts its line; the 200 lines begin 32 lines after the
// field's sync ends: the middle of the tube.
constexpr int kLineDots = Video::kLineCharacters * Video::kCharacterDots;
constexpr int kSyncCentre = 32;
constexpr int kVisibleDots = 720;
constexpr int kLeftTrim = 112 - (kVisibleDots - 640) / 2;
constexpr int kTopLine = 20;
constexpr int kVisibleLines = 224;
constexpr int kRowsPerLine = 2;
// A tube shows 753 of these dots across and 242 lines down in 4:3.
constexpr double kAspect = 1.377;

devices::CrtMonitor::Profile monitor_profile() {
  devices::CrtMonitor::Profile profile;
  profile.pixel_hz = Video::kDotClockHz;
  profile.line_pixels = kLineDots;
  profile.buffer_width = kLineDots;
  profile.h_pulse_centre = kSyncCentre;
  profile.field_lines = Video::kLines;
  profile.buffer_lines = kRowsPerLine * (Video::kLines + 1);
  profile.trim_left = kLeftTrim;
  profile.trim_right = kLineDots - kLeftTrim - kVisibleDots;
  // the monitor draws a field that isn't interlaced one row down: this keeps the two rows of a line together
  profile.trim_top = kRowsPerLine * kTopLine + 1;
  profile.trim_bottom = profile.buffer_lines - kRowsPerLine * (kTopLine + kVisibleLines) - 1;
  profile.display_aspect = kAspect;
  profile.interlace_rows = true;
  return profile;
}

} // namespace

Video::Video() : crtc_(Crtc::Type::Type0, *this), monitor_(monitor_profile()) {}

void Video::power_on() {
  memory_.fill(0);
  crtc_.hard_reset();
  reset();
}

void Video::reset() {
  palette_.fill(0);
  palette_black_ = true;
  control_ = 0;
  crtc_.reset();
}

void Video::set_colour(int index, std::uint8_t value) {
  palette_[static_cast<std::size_t>(index)] = value & kWhite;
  palette_black_ = std::ranges::all_of(palette_, [](std::uint8_t colour) { return colour == 0; });
}

std::uint8_t Video::read(std::uint16_t address, int select) const {
  int value = 0xFF; // planes that are read together are ANDed
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    if ((select >> plane & 1) == 0) {
      value &= memory_[plane * kPlaneSize + address % kPlaneSize];
    }
  }
  return static_cast<std::uint8_t>(value);
}

void Video::write(std::uint16_t address, int select, std::uint8_t value) {
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    if ((select >> plane & 1) == 0) {
      memory_[plane * kPlaneSize + address % kPlaneSize] = value;
    }
  }
}

int Video::text_pattern(int address, bool right_half) const {
  const std::uint8_t* text = memory_.data() + 3 * kPlaneSize;
  const auto at = static_cast<std::size_t>(address) % kTextSize;
  const int attributes = text[kTextSize + at];
  const int raster = crtc_.ra();
  int pattern = raster < kFontRows ? font_[static_cast<std::size_t>(text[at] * kFontRows + raster)] : 0;
  if ((attributes & kReverse) != 0) {
    pattern ^= 0xFF;
  }
  if ((attributes & kSecret) != 0 || ((attributes & kBlink) != 0 && blink_ >= kBlinkFields / 2)) {
    pattern = 0;
  }
  if ((control_ & k80Columns) != 0) {
    return pattern;
  }
  // 40 columns: a character is two wide, each half of its pattern drawn in dots of twice the width.
  const int half = right_half ? pattern & 0x0F : pattern >> 4;
  int wide = 0;
  for (int dot = 0; dot < 4; ++dot) {
    wide |= (half >> dot & 1) != 0 ? 3 << (2 * dot) : 0;
  }
  return wide;
}

void Video::draw(std::array<std::uint32_t, kCharacterDots>& dots, bool cursor) const {
  const std::size_t at = graphics_address_ % kPlaneSize;
  const int blue = memory_[at];
  const int red = memory_[kPlaneSize + at];
  const int green = memory_[2 * kPlaneSize + at];

  const bool right_half = (crtc_.vma() & 1) != 0;
  const int address = (control_ & k80Columns) != 0 ? crtc_.vma() : crtc_.vma() & ~1;
  const int text = cursor ? 0xFF : text_pattern(address, right_half);
  int ink = kWhite;
  if (!cursor && (control_ & kWhiteText) == 0) {
    ink = memory_[3 * kPlaneSize + kTextSize + static_cast<std::size_t>(address) % kTextSize] & kTextColour;
  }

  for (std::size_t dot = 0; dot < dots.size(); ++dot) {
    const int bit = kCharacterDots - 1 - static_cast<int>(dot);
    int colour = (blue >> bit & 1) | (red >> bit & 1) << 1 | (green >> bit & 1) << 2;
    if ((text >> bit & 1) != 0) {
      colour = ink;
    } else if (palette_black_) {
      colour = (colour & control_ & kPlanesInWhite) != 0 ? kWhite : 0;
    } else {
      colour = palette_[static_cast<std::size_t>(colour)];
    }
    dots[dot] = kPixels[static_cast<std::size_t>(colour)];
  }
}

void Video::run_character(bool render) {
  crtc_.clock();
  std::array<std::uint32_t, kCharacterDots> dots;
  dots.fill(kPixels[0]);
  if (crtc_.disptmg()) {
    const bool starts = crtc_.cudisp();
    const bool second_half = (control_ & k80Columns) == 0 && (crtc_.vma() & 1) != 0 && cursor_before_;
    if (render) {
      draw(dots, starts || second_half);
    }
    cursor_before_ = starts;
    ++graphics_address_;
  }

  const bool vsync = crtc_.vsync();
  if (vsync && !vsync_seen_) {
    // The graphics have a counter of their own, as their lines go on while the text's rows repeat.
    graphics_address_ = static_cast<std::uint16_t>((crtc_.reg(12) << 8 | crtc_.reg(13)) << 3);
    blink_ = static_cast<std::uint8_t>((blink_ + 1) % kBlinkFields);
    if (!picture_done_) {
      monitor_.end_frame(); // a whole field is on the tube
      picture_done_ = true;
    }
  }
  vsync_seen_ = vsync;
  for (const std::uint32_t colour : dots) {
    monitor_.video_clock(colour, crtc_.hsync(), vsync, render);
  }
  ++character_;
}

void Video::end_frame() {
  if (!picture_done_) {
    monitor_.end_frame();
  }
  picture_done_ = false;
  character_ -= kFrameCharacters;
}

emu::VideoView Video::view() const {
  return {monitor_.picture().data(), monitor_.width(),          monitor_.height(), monitor_.width(),
          monitor_.width(),          monitor_.virtual_height(), kRowsPerLine};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("palette_black", palette_black_);
    archive.sync("control", control_);
    archive.sync("graphics_address", graphics_address_);
    archive.sync("cursor_before", cursor_before_);
    archive.sync("blink", blink_);
    archive.sync("vsync_seen", vsync_seen_);
    archive.sync("character", character_);
    crtc_.sync_state(archive);
    monitor_.sync_state(archive);
  });
}

} // namespace vitrine::cores::multi8

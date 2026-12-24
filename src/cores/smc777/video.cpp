// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From the SMC-70/777 system I/O map (2021-09-23, Japanese, by its users), and for the plain colours MAME's driver
// (src/mame/sony/smc777.cpp, BSD-3-Clause, Angelo Salese).

#include "cores/smc777/video.h"

namespace vitrine::cores::smc777 {
namespace {

// Port &20.
constexpr std::uint8_t kWideText = 0x80; // 40 columns, a page at the even addresses and one at the odd
constexpr std::uint8_t kTextPage = 0x40;
constexpr std::uint8_t kWhiteForBlue = 0x20; // the last of the four colours
constexpr std::uint8_t kFineGraphics = 0x08; // 640 x 200 in 4 colours, else 320 x 200 in 16

// A character's attributes.
constexpr std::uint8_t kPlainWhite = 0x80;
constexpr std::uint8_t kBlink = 0x40;
constexpr std::uint8_t kReverse = 0x20;
constexpr int kBackgroundShift = 3;
constexpr std::uint8_t kColour = 0x07;
constexpr std::uint8_t kBlinkField = 0x10; // half a blink's fields

constexpr int kWhite = 7;
constexpr int kTransparent = -1;

constexpr std::array<std::array<std::uint8_t, 4>, 2> kFineColours = {{{0, 4, 2, 1}, {0, 4, 2, kWhite}}};

// The colours without the palette board, a digit each for red, green and blue.
constexpr std::array<std::uint16_t, 16> kPlainColours = {0x000, 0x00F, 0x0F0, 0x0FF, 0xF00, 0xF0F, 0xFF0, 0xFFF,
                                                         0x141, 0x172, 0xD52, 0xE92, 0x158, 0x19E, 0xF79, 0x888};

constexpr std::uint32_t pixel(int red, int green, int blue) {
  constexpr int kStep = 0x11;
  return 0xFF000000u | static_cast<std::uint32_t>(red * kStep << 16 | green * kStep << 8 | blue * kStep);
}
constexpr std::array<std::uint32_t, 16> plain_pixels() {
  std::array<std::uint32_t, 16> pixels{};
  for (std::size_t index = 0; index < pixels.size(); ++index) {
    const int colour = kPlainColours[index];
    pixels[index] = pixel(colour >> 8, colour >> 4 & 0x0F, colour & 0x0F);
  }
  return pixels;
}
constexpr std::array<std::uint32_t, 16> kPlainPixels = plain_pixels();
constexpr std::uint32_t kBlack = 0xFF000000u;

// Where the monitor puts the picture. With the ROM's registers the line's sync lasts 10 characters and the dots begin
// 24 after it, and the 200 lines begin 35 lines after the field's sync ends: near enough the middle of the tube.
constexpr int kSyncCentre = 40;
constexpr int kPictureStart = 24 * 8 + kSyncCentre; // after the sync's centre
constexpr int kVisibleDots = 720;
constexpr int kLeftTrim = kPictureStart - kSyncCentre - (kVisibleDots - 640) / 2;
constexpr int kTopLine = 23;
constexpr int kVisibleLines = 224;
constexpr int kRowsPerLine = 2;
// A television shows 848 of these dots across and 242 lines down in 4:3.
constexpr double kAspect = 1.225;

devices::CrtMonitor::Profile monitor_profile() {
  devices::CrtMonitor::Profile profile;
  profile.pixel_hz = Video::kClockHz;
  profile.line_pixels = Video::kLineDots;
  profile.buffer_width = Video::kLineDots;
  profile.h_pulse_centre = kSyncCentre;
  profile.field_lines = Video::kLines;
  profile.buffer_lines = kRowsPerLine * Video::kLines;
  profile.trim_left = kLeftTrim;
  profile.trim_right = Video::kLineDots - kLeftTrim - kVisibleDots;
  profile.trim_top = kRowsPerLine * kTopLine;
  profile.trim_bottom = kRowsPerLine * (Video::kLines - kTopLine - kVisibleLines);
  profile.display_aspect = kAspect;
  return profile;
}

} // namespace

Video::Video(bool palette_board)
    : palette_board_(palette_board), crtc_(Crtc::Type::Type0, *this), monitor_(monitor_profile()) {
  set_shown_colours();
}

void Video::power_on() {
  text_.fill(0);
  attributes_.fill(0);
  characters_.fill(0);
  graphics_.fill(0);
  levels_ = {};
  set_shown_colours();
  mode_ = 0;
  border_ = 0;
  blank_ = false;
  text_palette_ = false;
  graphics_palette_ = false;
  crtc_.hard_reset();
}

void Video::set_level(int colour, int component, std::uint8_t level) {
  if (component < 3) {
    levels_[static_cast<std::size_t>(colour)][static_cast<std::size_t>(component)] = level;
    set_shown_colours();
  }
}

void Video::set_shown_colours() {
  for (std::size_t index = 0; index < kColours; ++index) {
    const auto& level = levels_[index];
    palette_[index] = pixel(level[0], level[1], level[2]);
  }
}

void Video::draw_graphics(const Fetch& fetch, Dots& dots) const {
  const Colours& colours = graphics_palette_ ? palette_ : kPlainPixels;
  const std::size_t base = static_cast<std::size_t>((fetch.address * 2 & 0xFFF) | (fetch.raster & 7) << 12);
  const std::array<std::uint8_t, 2> bytes = {graphics_[base], graphics_[base + 1]};
  if ((mode_ & kFineGraphics) != 0) {
    const auto& four = kFineColours[(mode_ & kWhiteForBlue) != 0 ? 1 : 0];
    for (std::size_t dot = 0; dot < dots.size(); ++dot) {
      const int shift = 6 - 2 * static_cast<int>(dot % 4);
      dots[dot] = colours[four[static_cast<std::size_t>(bytes[dot / 4] >> shift & 3)]];
    }
  } else {
    for (std::size_t dot = 0; dot < dots.size(); ++dot) {
      const int byte = bytes[dot / 4];
      dots[dot] = colours[static_cast<std::size_t>(dot % 4 < 2 ? byte >> 4 : byte & 0x0F)];
    }
  }
}

void Video::draw_text(const Fetch& fetch, Dots& dots) const {
  const Colours& colours = text_palette_ ? palette_ : kPlainPixels;
  const bool wide = (mode_ & kWideText) != 0;
  int address = fetch.address;
  if (wide) {
    address = (address & ~1) | ((mode_ & kTextPage) != 0 ? 1 : 0);
  }
  const auto at = static_cast<std::size_t>(address) % kTextSize;
  const std::uint8_t attribute = (attributes_[at] & kPlainWhite) != 0 ? std::uint8_t{kWhite} : attributes_[at];
  int pattern = characters_[static_cast<std::size_t>(text_[at] * 8 + (fetch.raster & 7))];
  if ((attribute & kReverse) != 0) {
    pattern ^= 0xFF;
  }
  if (wide) {
    // four of the pattern's dots, each twice
    pattern = (fetch.address & 1) != 0 ? pattern : pattern >> 4;
  }
  const int ink = attribute & kColour;
  const std::array<int, 4> backgrounds = {kTransparent, kWhite, 0, ink + 8};
  const int paper = backgrounds[static_cast<std::size_t>(attribute >> kBackgroundShift & 3)];
  const bool blinked = (attribute & kBlink) != 0 && (fields_ & kBlinkField) != 0;
  for (int dot = 0; dot < kCharacterDots; ++dot) {
    const int bit = wide ? 3 - dot / 2 : 7 - dot;
    const int colour = (pattern >> bit & 1) != 0 && !blinked ? ink : paper;
    if (colour != kTransparent) {
      dots[static_cast<std::size_t>(dot)] = colours[static_cast<std::size_t>(colour)];
    }
  }
}

void Video::run_character(bool render) {
  const Fetch fetch = pipeline_[1];
  pipeline_[1] = pipeline_[0];
  crtc_.clock();
  pipeline_[0] = {crtc_.vma(), crtc_.ra()};

  Dots dots;
  if (blank_) {
    dots.fill(kBlack);
  } else if (!crtc_.disptmg()) {
    dots.fill(kPlainPixels[border_]);
  } else if (render) {
    // with 40 columns the cursor lasts for both halves of its character
    if ((mode_ & kWideText) == 0 || (fetch.address & 1) == 0) {
      cursor_ = crtc_.cudisp();
    }
    draw_graphics(fetch, dots);
    if (cursor_) {
      dots.fill((text_palette_ ? palette_ : kPlainPixels)[kWhite]);
    } else {
      draw_text(fetch, dots);
    }
  } else {
    dots.fill(kBlack);
  }

  const bool vsync = crtc_.vsync();
  if (vsync && !vsync_seen_ && !picture_done_) {
    monitor_.end_frame(); // a whole field is on the tube
    picture_done_ = true;
  }
  vsync_seen_ = vsync;
  for (const std::uint32_t colour : dots) {
    monitor_.video_clock(colour, crtc_.hsync(), vsync, render);
  }
  dot_ += kCharacterDots;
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
    archive.sync_array("text", std::span(text_));
    archive.sync_array("attributes", std::span(attributes_));
    archive.sync_array("characters", std::span(characters_));
    archive.sync_array("graphics", std::span(graphics_));
    for (auto& level : levels_) {
      archive.sync_array("level", std::span(level));
    }
    for (Fetch& fetch : pipeline_) {
      archive.sync("address", fetch.address);
      archive.sync("raster", fetch.raster);
    }
    archive.sync("mode", mode_);
    archive.sync("border", border_);
    archive.sync("fields", fields_);
    archive.sync("blank", blank_);
    archive.sync("text_palette", text_palette_);
    archive.sync("graphics_palette", graphics_palette_);
    archive.sync("cursor", cursor_);
    archive.sync("vsync_started", vsync_started_);
    archive.sync("vsync_seen", vsync_seen_);
    archive.sync("dot", dot_);
    crtc_.sync_state(archive);
    monitor_.sync_state(archive);
  });
  if (archive.is_reading()) {
    set_shown_colours();
  }
}

} // namespace vitrine::cores::smc777

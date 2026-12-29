// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0
//               src/devices/bus/isa/cga.cpp (github.com/mamedev/mame), `isa8_cga_m24_device`: the second mode
//   register, what it does to the graphics modes' addresses, and the status register
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/m24_video.h"

#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::size_t kMemoryBytes = 0x8000;
constexpr int kPageTwo = 0x4000;

// The window of the raster of 928 dots by 432 lines that is shown, counted from the sync pulses. In the modes of 16
// dots to a character the PROM puts the pulse 16 dots later, and the picture that much further to the left.
constexpr int kFirstDot = 168;
constexpr int kFirstLine = 24;
constexpr int kVirtualHeight = 516; // 640 by 400 dots fill a picture of four to three, with 480 lines
constexpr int kEarliestLineEnd = 800;
constexpr int kLatestLineEnd = 1100;
constexpr int kEarliestFieldEnd = 360;
constexpr int kLatestFieldEnd = 500;

constexpr int kCursorBlinkFields = 8;
constexpr int kTextBlinkFields = 16;

constexpr std::array<std::uint32_t, 16> kColors{0xFF000000, 0xFF0000AA, 0xFF00AA00, 0xFF00AAAA, 0xFFAA0000, 0xFFAA00AA,
                                                0xFFAA5500, 0xFFAAAAAA, 0xFF555555, 0xFF5555FF, 0xFF55FF55, 0xFF55FFFF,
                                                0xFFFF5555, 0xFFFF55FF, 0xFFFFFF55, 0xFFFFFFFF};

} // namespace

M24Video::M24Video(std::span<const std::uint8_t> roms)
    : font_(kFontBytes), prom_(kPromBytes), memory_(kMemoryBytes),
      crtc_(devices::Crtc6845<M24Video>::Type::Type0, *this),
      screen_(static_cast<std::size_t>(kScreenDots) * kScreenLines),
      pixels_(static_cast<std::size_t>(kWidth) * kHeight, kColors[0]) {
  if (roms.size() >= kFontBytes + kPromBytes) {
    std::ranges::copy(roms.first(kFontBytes), font_.begin());
    std::ranges::copy(roms.subspan(kFontBytes, kPromBytes), prom_.begin());
  }
  crtc_.hard_reset();
}

void M24Video::reset() {
  crtc_.reset();
  mode_ = 0;
  mode_two_ = 0;
  color_ = 0;
  update_colors();
}

// ---- time ----

void M24Video::run_to(std::int64_t time) {
  const std::int64_t dot = time / kM24DotTicks;
  while (character_start_ + character_width_ <= dot) {
    draw_character();
    next_character();
  }
}

void M24Video::next_character() {
  beam_x_ += character_width_;
  character_start_ += character_width_;
  crtc_.clock();
  character_width_ = text_80() ? 8 : 16;
  if (crtc_.vsync() && !vsync_ && beam_y_ >= kEarliestFieldEnd) {
    end_field();
  }
  vsync_ = crtc_.vsync();
  if ((crtc_.hsync() && !hsync_ && beam_x_ >= kEarliestLineEnd) || beam_x_ >= kLatestLineEnd) {
    end_line();
  }
  hsync_ = crtc_.hsync();
}

void M24Video::end_line() {
  beam_x_ = 0;
  if (++beam_y_ >= kLatestFieldEnd) {
    end_field();
  }
}

void M24Video::end_field() {
  for (int y = 0; y < kHeight; ++y) {
    const std::uint8_t* dots = screen_.data() + static_cast<std::size_t>(y + kFirstLine) * kScreenDots + kFirstDot;
    std::uint32_t* target = pixels_.data() + static_cast<std::size_t>(y) * kWidth;
    for (int x = 0; x < kWidth; ++x) {
      target[x] = kColors[dots[x]];
    }
  }
  std::ranges::fill(screen_, std::uint8_t{0});
  beam_y_ = 0;
  ++fields_;
}

emu::VideoView M24Video::video() const { return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kVirtualHeight, 1}; }

// ---- the picture ----

void M24Video::draw_character() {
  std::uint8_t* line = screen_.data() + static_cast<std::size_t>(beam_y_) * kScreenDots + beam_x_;
  if (!crtc_.disptmg()) {
    const bool blanked = crtc_.hsync() || crtc_.vsync();
    const bool two_colors = graphics() && ((mode_ & 0x10) != 0 || fine());
    std::fill_n(line, character_width_, blanked || two_colors ? std::uint8_t{0} : palette_[0]);
    return;
  }
  if ((mode_ & 0x08) == 0) {
    std::fill_n(line, character_width_, std::uint8_t{0});
    return;
  }
  if (!graphics()) {
    draw_text(line);
    return;
  }
  const int bank = fine() ? crtc_.ra() & 3 : crtc_.ra() >> 1 & 1;
  const int page = (mode_two_ & 0x08) != 0 && !fine() ? kPageTwo : 0;
  const auto address = static_cast<std::size_t>(page | bank << 13 | (crtc_.vma() << 1 & 0x1FFF));
  const int word = memory_[address] << 8 | memory_[address + 1];
  // The 400 lines are of two colours whatever the first mode register says.
  if ((mode_ & 0x10) != 0 || fine()) {
    const auto color = static_cast<std::uint8_t>(color_ & 15);
    for (int x = 0; x < 16; ++x) {
      line[x] = (word >> (15 - x) & 1) != 0 ? color : std::uint8_t{0};
    }
    return;
  }
  for (int x = 0; x < 16; ++x) {
    line[x] = palette_[static_cast<std::size_t>(word >> (14 - (x & ~1)) & 3)];
  }
}

void M24Video::draw_text(std::uint8_t* line) const {
  const int page = (mode_two_ & 0x08) != 0 && !fine() ? kPageTwo : 0;
  const auto address = static_cast<std::size_t>(page | (crtc_.vma() << 1 & 0x3FFF));
  const int character = memory_[address];
  const int attribute = memory_[address + 1];
  const bool blinking = (mode_ & 0x20) != 0;
  const auto foreground = static_cast<std::uint8_t>(attribute & 15);
  const auto background = static_cast<std::uint8_t>(attribute >> 4 & (blinking ? 7 : 15));
  int row = font_[static_cast<std::size_t>(character << 4 | (crtc_.ra() & 15))];
  const bool cursor = crtc_.cudisp();
  if (blinking && (attribute & 0x80) != 0 && !cursor && (fields_ / kTextBlinkFields & 1) != 0) {
    row = 0;
  }
  if (cursor && (fields_ / kCursorBlinkFields & 1) == 0) {
    row = 0xFF;
  }
  const int shift = character_width_ == 16 ? 1 : 0;
  for (int x = 0; x < character_width_; ++x) {
    line[x] = (row >> (7 - (x >> shift)) & 1) != 0 ? foreground : background;
  }
}

// ---- registers ----

void M24Video::update_colors() {
  const int bright = (color_ & 0x10) >> 1;
  palette_[0] = color_ & 15;
  const bool red = (mode_ & 0x04) != 0; // cyan, red and white
  const int blue = (color_ & 0x20) != 0 ? 1 : 0;
  palette_[1] = static_cast<std::uint8_t>((red ? 3 : 2 | blue) | bright);
  palette_[2] = static_cast<std::uint8_t>((red ? 4 : 4 | blue) | bright);
  palette_[3] = static_cast<std::uint8_t>((red ? 7 : 6 | blue) | bright);
}

std::uint8_t M24Video::read_port(int port) {
  if (port < 8) {
    return (port & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : std::uint8_t{0xFF};
  }
  if (port == 0x0A) {
    constexpr int kNoExpansion = 0xC0;
    constexpr int kPenSwitch = 0x04;
    return static_cast<std::uint8_t>(kNoExpansion | (crtc_.vsync() ? 8 : 0) | kPenSwitch | (crtc_.disptmg() ? 0 : 1));
  }
  return port == 0x0E ? mode_two_ : std::uint8_t{0xFF};
}

void M24Video::write_port(int port, std::uint8_t value) {
  if (port < 8) {
    if ((port & 1) != 0) {
      // The PROM's address is the register's number and the value.
      crtc_.write_data(prom_[static_cast<std::size_t>((crtc_.index() & 15) << 8 | value)]);
    } else {
      crtc_.write_index(value);
    }
    return;
  }
  switch (port) {
  case 0x08:
    mode_ = value;
    update_colors();
    break;
  case 0x09:
    color_ = value;
    update_colors();
    break;
  case 0x0E:
    mode_two_ = value;
    break;
  default:
    break;
  }
}

void M24Video::sync_state(emu::StateArchive& archive) {
  archive.section("m24_video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    crtc_.sync_state(archive);
    archive.sync("mode", mode_);
    archive.sync("mode_two", mode_two_);
    archive.sync("color", color_);
    archive.sync("character_start", character_start_);
    archive.sync("character_width", character_width_);
    archive.sync("beam_x", beam_x_);
    archive.sync("beam_y", beam_y_);
    archive.sync("hsync", hsync_);
    archive.sync("vsync", vsync_);
    archive.sync("fields", fields_);
    archive.sync_array("screen", std::span(screen_));
  });
  if (archive.is_reading()) {
    update_colors();
  }
}

} // namespace vitrine::cores::ibmpc

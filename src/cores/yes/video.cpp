// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/yes/video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::yes {
namespace {

// Port 5E0h, as far as the picture goes.
constexpr int kWide = 0x01; // characters of double width; with kFine, four colours
constexpr int kText = 0x02;
constexpr int kFine = 0x04;       // 640 dots across
constexpr int kSixteen = 0x08;    // 320 in sixteen colours
constexpr int kEnabled = 0x10;    // the palette can be written while it is clear
constexpr int kBlinkedOff = 0x40; // the BIOS turns it over again and again

constexpr std::uint32_t kDark = 0xFF000000;

constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF000000, 0xFF0000AA, 0xFF00AA00, 0xFF00AAAA, 0xFFAA0000, 0xFFAA00AA, 0xFFAA5500, 0xFFAAAAAA,
    0xFF555555, 0xFF5555FF, 0xFF55FF55, 0xFF55FFFF, 0xFFFF5555, 0xFFFF55FF, 0xFFFFFF55, 0xFFFFFFFF,
};

} // namespace

Video::Video(std::vector<std::uint8_t> characters)
    : characters_(std::move(characters)), listener_{this}, crtc_(devices::Crtc6845<Listener>::Type::Type0, listener_),
      drawing_(std::size_t{kPitch} * kMostLines), shown_(drawing_.size()), pixels_(drawing_.size(), kDark),
      colours_(kColours) {}

void Video::power_on() {
  crtc_.hard_reset();
  std::ranges::fill(drawing_, std::uint8_t{0});
  std::ranges::fill(shown_, std::uint8_t{0});
  palette_.fill(0);
  column_ = 0;
  widest_ = 0;
  line_ = 0;
  reset();
  show();
}

void Video::reset() {
  crtc_.reset();
  mode_ = 0;
}

void Video::set_palette(std::size_t entry, std::uint8_t value) {
  palette_[entry & 15] = static_cast<std::uint8_t>(~value & 0x0F);
}

void Video::set_phosphor(std::uint32_t colour) {
  if (colour == 0) {
    colours_ = kColours;
  } else {
    for (std::size_t i = 0; i < colours_.size(); ++i) {
      constexpr std::uint32_t kGrey = 85;
      constexpr std::uint32_t kNormal = 170;
      const std::uint32_t level = ((i & 7) != 0 ? kNormal : 0) + ((i & 8) != 0 ? kGrey : 0);
      const auto part = [&](int shift) { return (colour >> shift & 0xFF) * level / 255 << shift; };
      colours_[i] = kDark | part(16) | part(8) | part(0);
    }
  }
  show();
}

// ---- the beam ----

void Video::end_line() {
  if (column_ > 0) {
    widest_ = std::max(widest_, column_);
    ++line_;
  }
  column_ = 0;
}

void Video::end_field() {
  if (line_ > 0) {
    width_ = std::min(widest_, kMostColumns) * kDots;
    height_ = std::min(line_, kMostLines);
    std::swap(drawing_, shown_);
  } else {
    std::ranges::fill(shown_, std::uint8_t{0});
  }
  std::ranges::fill(drawing_, std::uint8_t{0});
  line_ = 0;
  widest_ = 0;
  show();
}

void Video::show() {
  std::ranges::transform(shown_, pixels_.begin(), [this](std::uint8_t dot) { return colours_[dot & 15]; });
}

void Video::clock(std::span<const std::uint8_t, kMemory> memory) {
  crtc_.clock();
  if (!crtc_.disptmg()) {
    return;
  }
  const int column = column_;
  ++column_;
  if (column >= kMostColumns || line_ >= kMostLines || (mode_ & kEnabled) == 0) {
    return;
  }
  // Text is in one piece; of the dots, each of four lines has 16K of its own.
  const auto address = static_cast<unsigned>(crtc_.vma());
  const unsigned at = (mode_ & kText) != 0 ? (address & 0x3FFF) << 2
                                           : (address & 0x0FFF) << 2 | static_cast<unsigned>(crtc_.ra() & 3) << 14;
  std::array<std::uint8_t, 4> cell{memory[at], memory[at + 1], memory[at + 2], memory[at + 3]};
  std::uint8_t* out =
      &drawing_[(static_cast<std::size_t>(line_) * kMostColumns + static_cast<std::size_t>(column)) * kDots];
  if ((mode_ & kText) != 0) {
    draw_text(out, cell);
  } else {
    draw_dots(out, cell);
  }
}

// An attribute: bits 0 to 3 are the character's entry of the palette, 4 and 5 the background's, 6 the other half of the
// character ROM, 7 blinks.
void Video::draw_text(std::uint8_t* out, std::span<const std::uint8_t, 4> cell) const {
  constexpr int kBlinks = 0x80;
  constexpr int kOtherSet = 0x40;
  const bool wide = (mode_ & kWide) != 0;
  const int repeat = wide ? 2 : 1;
  const int cursor = crtc_.cudisp() ? 0xFF : 0;
  for (std::size_t i = 0; i < (wide ? 1U : 2U); ++i) {
    const int attribute = cell[i * 2 + 1];
    const std::size_t glyph = ((attribute & kOtherSet) != 0 ? 0x1000U : 0U) | static_cast<std::size_t>(cell[i * 2])
                                                                                  << 4;
    const std::uint8_t back = palette_[static_cast<std::size_t>(attribute >> 4 & 3)];
    const bool hidden = (attribute & kBlinks) != 0 && (mode_ & kBlinkedOff) != 0;
    const std::uint8_t front = hidden ? back : palette_[static_cast<std::size_t>(attribute & 15)];
    const int bits = characters_[glyph | static_cast<std::size_t>(crtc_.ra() & 15)] ^ cursor;
    for (int dot = 7; dot >= 0; --dot) {
      out = std::fill_n(out, repeat, (bits >> dot & 1) != 0 ? front : back);
    }
  }
}

void Video::draw_dots(std::uint8_t* out, std::span<const std::uint8_t, 4> cell) const {
  for (std::size_t i = 0; i < 4; i += 2) {
    const int even = cell[i];
    const int odd = cell[i + 1];
    if ((mode_ & kFine) != 0) { // two planes
      for (int dot = 7; dot >= 0; --dot) {
        *out++ = palette_[static_cast<std::size_t>((even >> dot & 1) | (odd >> dot & 1) << 1)];
      }
    } else if ((mode_ & kSixteen) != 0) { // bits 0 and 1 in the even byte, 2 and 3 in the odd one
      for (int shift = 6; shift >= 0; shift -= 2) {
        out = std::fill_n(out, 2, palette_[static_cast<std::size_t>((even >> shift & 3) | (odd >> shift & 3) << 2)]);
      }
    } else { // 160 across: only the even bytes, the left dot in the low half
      out = std::fill_n(out, 4, palette_[static_cast<std::size_t>(even & 15)]);
      out = std::fill_n(out, 4, palette_[static_cast<std::size_t>(even >> 4)]);
    }
  }
}

emu::VideoView Video::view() const {
  constexpr int kVirtualWidth = 640;
  constexpr int kVirtualHeight = 480;
  emu::VideoView view;
  view.pixels = pixels_.data();
  view.width = width_;
  view.height = height_;
  view.pitch = kPitch;
  view.virtual_width = kVirtualWidth;
  view.virtual_height = kVirtualHeight;
  return view;
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    crtc_.sync_state(archive);
    archive.sync_array("drawing", std::span(drawing_));
    archive.sync_array("shown", std::span(shown_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("mode", mode_);
    archive.sync("column", column_);
    archive.sync("widest", widest_);
    archive.sync("line", line_);
    archive.sync("width", width_);
    archive.sync("height", height_);
  });
  if (archive.is_reading()) {
    show();
  }
}

} // namespace vitrine::cores::yes

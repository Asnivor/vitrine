// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/bml3/video.h"

#include <algorithm>

namespace vitrine::cores::bml3 {
namespace {

// The part of the signal a monitor shows, from each sync, in characters of the 80 and in lines.
constexpr int kFirstPlace = 27;
constexpr int kPlaces = 90;
constexpr int kFirstLine = 18;
constexpr int kLines = 240;
constexpr int kDots = 8; // in a character
constexpr int kWidth = kPlaces * kDots;

constexpr int kAddressMask = 0x3FFF;
constexpr int kMemoryStart = 0x0400; // the CRTC counts from here, as the processor does

constexpr std::uint32_t kBlack = 0xFF000000;
// Green, red and blue are bits 2, 1 and 0.
constexpr std::array<std::uint32_t, 8> kColours = {kBlack,     0xFF0000FF, 0xFFFF0000, 0xFFFF00FF,
                                                   0xFF00FF00, 0xFF00FFFF, 0xFFFFFF00, 0xFFFFFFFF};

// Which of the S1's sixteen colours it is; the Level 3's eight are among them.
int colour_number(std::uint32_t pixel) {
  int number = 0;
  while (number < 15 && S1Picture::colour_of(number) != pixel) {
    ++number;
  }
  return number;
}

} // namespace

Video::Video() : pixels_(static_cast<std::size_t>(kWidth) * kLines * 2, kBlack) {}

void Video::power_on() {
  memory.fill(0);
  colours.fill(0);
  for (auto& plane : patterns_) {
    plane.fill(0);
  }
  crtc_.hard_reset();
  std::fill(pixels_.begin(), pixels_.end(), kBlack);
  two_fields_ = false;
  field_ = false;
  displayed_ = false;
  line_ = 0;
  first_line_ = 0;
  shown_lines_ = 0;
  place_ = 0;
  cursor_ = false;
  reset();
}

void Video::reset() {
  crtc_.reset();
  mode_ = 0;
  tall_characters_ = false;
  pattern_fitted_ = false;
  pattern_writing_ = false;
  pattern_colours_ = 0;
}

void Video::set_pattern_writing(bool writing) {
  pattern_fitted_ = true;
  pattern_writing_ = writing;
}

void Video::write_pattern(std::size_t address, std::uint8_t value) {
  for (std::size_t plane = 0; plane < patterns_.size(); ++plane) {
    if (((pattern_colours_ >> plane) & 1) != 0) {
      patterns_[plane][address % kPatternSize] = value;
    }
  }
}

// ---- the beam ----

void Video::crtc_hsync_on() {
  ++line_;
  if (displayed_) {
    ++shown_lines_;
  }
  place_ = 0;
  clear_line();
}

void Video::crtc_vsync_on() {
  field_ = true;
  line_ = 0;
  shown_lines_ = 0;
  displayed_ = false;
  if (interlaced() != two_fields_) {
    two_fields_ = interlaced();
    std::fill(pixels_.begin(), pixels_.end(), kBlack);
  }
}

// Black, until the picture's characters are drawn over it.
void Video::clear_line() {
  int row = buffer_row();
  if (two_fields_ && !displayed_ && row >= 0) {
    row ^= 1; // from the sync to the picture the CRTC still counts the lines of the field before
  }
  if (row >= 0) {
    std::fill_n(pixels_.data() + static_cast<std::ptrdiff_t>(row) * kWidth, kWidth, kBlack);
  }
}

// Of two fields, each has every other row. Their syncs are half a line apart, so the picture may begin a line later in
// one: both go by the even one's.
int Video::buffer_row() const {
  const int line = (displayed_ ? first_line_ + shown_lines_ : line_) - kFirstLine;
  if (line < 0 || line >= kLines) {
    return -1;
  }
  return two_fields_ ? line * 2 + (crtc_.ra() & 1) : line;
}

void Video::clock_character() {
  crtc_.clock();
  const int width = narrow_characters() ? 1 : 2;
  if (crtc_.disptmg()) {
    if (!displayed_) {
      displayed_ = true;
      if (!two_fields_ || (crtc_.ra() & 1) == 0) {
        first_line_ = line_;
      }
    }
    const int row = buffer_row();
    const int place = place_ - kFirstPlace;
    if (row >= 0 && place >= 0 && place + width <= kPlaces) {
      std::uint32_t* const out = pixels_.data() + static_cast<std::ptrdiff_t>(row) * kWidth + place * kDots;
      if (s1_ != nullptr) {
        draw_s1_character(out);
      } else {
        draw_character(out, width);
      }
    }
  }
  place_ += width;
}

// ---- a character ----

void Video::draw_character(std::uint32_t* out, int dot_width) {
  const bool coarse = (mode_ & kCoarse) != 0;
  const int raster = crtc_.ra();
  const int line = (two_fields_ ? raster >> 1 : raster) & 7;
  int address = crtc_.vma() - kMemoryStart;
  if (!coarse) {
    address += line * ((mode_ & kWide) != 0 ? 2 : 1) * kMemoryStart;
  }
  const auto cell = static_cast<std::size_t>(address & kAddressMask);
  const std::uint8_t value = memory[cell];
  const std::uint8_t colour = colours[cell];
  if (pattern_fitted_ && (colour & kPattern) != 0) {
    draw_pattern(out, dot_width, value, line);
    return;
  }

  int dots = dots_of(value, colour, line, raster & 1);
  if (((colour & kReversed) != 0) != crtc_.cudisp()) {
    dots = ~dots;
  }
  const std::uint32_t ink = kColours[colour & 7];
  const std::uint32_t paper = kColours[mode_ & kPaper];
  for (int dot = 0; dot < kDots; ++dot) {
    out = std::fill_n(out, dot_width, ((dots << dot) & 0x80) != 0 ? ink : paper);
  }
}

// The characters lie over the planes, which show through where a character has nothing or its colour is 0: Mario Bros.
// Special and Princess Tomato leave dots of that colour all over their pictures. With 40 in a row each takes two of the
// CRTC's.
void Video::draw_s1_character(std::uint32_t* out) {
  const int raster = crtc_.ra();
  const int line = (two_fields_ ? raster >> 1 : raster) & 7;
  const int address = crtc_.vma();
  const bool wide_text = s1_->wide_text();
  const bool second_half = !wide_text && (address & 1) != 0;
  const auto cell = static_cast<std::size_t>(wide_text ? address : address >> 1) % S1Picture::kTextSize;
  const std::uint8_t value = s1_->text[cell];
  const std::uint8_t colour = s1_->text_colours[cell];
  const bool pattern = pattern_fitted_ && (colour & kPattern) != 0;

  cursor_ = crtc_.cudisp() || (second_half && cursor_);
  int dots = pattern ? 0 : dots_of(value, colour, line, raster & 1);
  if (!pattern && ((colour & kReversed) != 0) != cursor_) {
    dots = ~dots;
  }
  S1Picture::Dots shown = s1_->dots(address, line);
  for (int number = 0; number < kDots; ++number) {
    const int dot = wide_text ? number : (number + (second_half ? kDots : 0)) / 2;
    std::size_t ink = ((dots << dot) & 0x80) != 0 ? colour & 7 : 0;
    if (pattern) {
      ink = pattern_colour(value, line, dot);
    }
    if (ink != 0) {
      shown[static_cast<std::size_t>(number)] = kColours[ink];
    }
  }
  std::copy(shown.begin(), shown.end(), out);
}

int Video::dots_of(std::uint8_t value, std::uint8_t colour, int line, int half) const {
  if ((colour & kGraphics) != 0) {
    // In the coarse picture bits 4-7 are the left half's four blocks and bits 0-3 the right half's, from the top.
    return (mode_ & kCoarse) != 0 ? ((value >> (line / 2)) & 0x11) * 0x0F : value;
  }
  // The first 128 characters are of eight lines. The others have eight lines of their own, between those, and sixteen
  // for the interlaced picture.
  const int character = (value & 0x7F) << 4 | line << 1;
  const int second_half = value >> 7;
  const int place = tall_characters_ ? (second_half << 11 | character | (second_half & half)) : character | second_half;
  return font_[static_cast<std::size_t>(place)];
}

void Video::draw_pattern(std::uint32_t* out, int dot_width, std::uint8_t value, int line) const {
  for (int dot = 0; dot < kDots; ++dot) {
    out = std::fill_n(out, dot_width, kColours[pattern_colour(value, line, dot)]);
  }
}

std::size_t Video::pattern_colour(std::uint8_t value, int line, int dot) const {
  if (pattern_writing_) {
    return 7; // while a program writes them they show as white squares (Sasaji's notes on the Mark 5)
  }
  const auto place = static_cast<std::size_t>(value * kDots + line);
  std::size_t colour = 0;
  for (std::size_t plane = 0; plane < patterns_.size(); ++plane) {
    colour |= static_cast<std::size_t>((patterns_[plane][place] >> (7 - dot)) & 1) << plane;
  }
  return colour;
}

// A field leaves the other one's rows as they are, so an interlaced picture belongs to the state: four bits a dot.
void Video::sync_fields(emu::StateArchive& archive) {
  std::vector<std::uint8_t> packed;
  if (two_fields_ && !archive.is_reading()) {
    packed.reserve(pixels_.size() / 2);
    for (std::size_t dot = 0; dot < pixels_.size(); dot += 2) {
      packed.push_back(static_cast<std::uint8_t>(colour_number(pixels_[dot]) << 4 | colour_number(pixels_[dot + 1])));
    }
  }
  archive.sync_vector("fields", packed);
  if (archive.is_reading() && packed.size() == pixels_.size() / 2) {
    for (std::size_t dot = 0; dot < pixels_.size(); dot += 2) {
      pixels_[dot] = S1Picture::colour_of(packed[dot / 2] >> 4);
      pixels_[dot + 1] = S1Picture::colour_of(packed[dot / 2] & 0x0F);
    }
  }
}

emu::VideoView Video::view() const {
  constexpr int kVirtualHeight = kWidth * 3 / 4;
  const int rows = two_fields_ ? 2 : 1;
  return {pixels_.data(), kWidth, kLines * rows, kWidth, kWidth, kVirtualHeight, rows};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("bml3_video", 1, [&] {
    archive.sync_array("memory", std::span(memory));
    archive.sync_array("colours", std::span(colours));
    archive.sync_array("blue", std::span(patterns_[0]));
    archive.sync_array("red", std::span(patterns_[1]));
    archive.sync_array("green", std::span(patterns_[2]));
    archive.sync("mode", mode_);
    archive.sync("tall_characters", tall_characters_);
    archive.sync("pattern_fitted", pattern_fitted_);
    archive.sync("pattern_writing", pattern_writing_);
    archive.sync("pattern_colours", pattern_colours_);
    archive.sync("two_fields", two_fields_);
    archive.sync("displayed", displayed_);
    archive.sync("line", line_);
    archive.sync("first_line", first_line_);
    archive.sync("shown_lines", shown_lines_);
    archive.sync("place", place_);
    archive.sync("cursor", cursor_);
    crtc_.sync_state(archive);
    sync_fields(archive);
  });
}

} // namespace vitrine::cores::bml3

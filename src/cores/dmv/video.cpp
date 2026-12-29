// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ncr/dmv.cpp (BSD-3-Clause, copyright-holders Sandro Ronco): what a character's
//               attribute bits are, and where the colour board's three planes lie

#include "cores/dmv/video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::dmv {

namespace {

constexpr int kColumns = 80;
constexpr int kGlyphLines = 16;
constexpr int kGlyphs = 128;

// The high byte of a character's word.
constexpr int kReverse = 0x01; // on the monochrome board
constexpr int kBlink = 0x02;
constexpr int kInkRed = 0x04; // on the colour board: the character's colour...
constexpr int kInkGreen = 0x08;
constexpr int kInkBlue = 0x10;
constexpr int kPaperRedOff = 0x20; // ...and its background's, a set bit taking the colour away
constexpr int kPaperGreenOff = 0x40;
constexpr int kPaperBlueOff = 0x80;

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kRed = 0x00FF0000;
constexpr std::uint32_t kGreen = 0x0000FF00;
constexpr std::uint32_t kBlue = 0x000000FF;

// The planes of the colour board, in the uPD7220's words.
constexpr std::size_t kGreenPlane = 0;
constexpr std::size_t kRedPlane = Video::kPlaneWords;
constexpr std::size_t kBluePlane = 2 * Video::kPlaneWords;

// The raster while the uPD7220 hasn't been told one.
constexpr int kDefaultLines = 425;
constexpr int kMostLines = 1000;

} // namespace

Video::Video(bool colour, std::vector<std::uint8_t> font)
    : colour_(colour), address_mask_(static_cast<std::uint32_t>(colour ? kMemoryWords - 1 : kPlaneWords - 1)),
      font_(std::move(font)), memory_(kMemoryWords), pixels_(static_cast<std::size_t>(kWidth) * kHeight, kBlack),
      gdc_(*this) {
  font_.resize(kFontSize);
  measure();
  line_ = kHeight; // a frame ends as the picture does
}

void Video::reset() { gdc_.reset(); }

std::span<std::uint8_t> Video::memory() {
  return {reinterpret_cast<std::uint8_t*>(memory_.data()), memory_.size() * sizeof(std::uint16_t)};
}

// ---- the ports ----

std::uint8_t Video::read(int port, std::int64_t time) {
  gdc_.run_to(gdc_clock(time));
  return (port & 1) == 0 ? status(time) : gdc_.read_data();
}

void Video::write(int port, std::uint8_t value, std::int64_t time) {
  gdc_.run_to(gdc_clock(time));
  if ((port & 1) == 0) {
    gdc_.write_parameter(value);
  } else {
    gdc_.write_command(value);
  }
}

std::uint8_t Video::status(std::int64_t time) const {
  const auto& timing = gdc_.timing();
  const int sync_line = timing.active_lines + timing.vertical_front;
  int value = gdc_.status();
  if (line_ >= sync_line && line_ < sync_line + timing.vertical_sync) {
    value |= Gdc::kVerticalSync;
  }
  if (gdc_clock(time) - line_clock_ >= std::int64_t{2} * timing.active_words) { // past the picture's part of the line
    value |= Gdc::kHorizontalBlank;
  }
  return static_cast<std::uint8_t>(value);
}

// ---- the uPD7220's memory: bit 0 of a word is its leftmost dot ----

std::uint16_t Video::gdc_read(std::uint32_t address) const { return memory_[address & address_mask_]; }

void Video::gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
  auto& word = memory_[address & address_mask_];
  switch (operation) {
  case Gdc::kReplace:
    word = static_cast<std::uint16_t>((word & ~mask) | data);
    break;
  case Gdc::kComplement:
    word = static_cast<std::uint16_t>(word ^ data);
    break;
  case Gdc::kReset:
    word = static_cast<std::uint16_t>(word & ~data);
    break;
  default:
    word = static_cast<std::uint16_t>(word | data);
    break;
  }
}

// ---- the raster ----

// The chip's clock: two to a word, so many to the line that is being shown.
std::int64_t Video::gdc_clock(std::int64_t time) const {
  const std::int64_t line_cycles = std::max<std::int64_t>(next_line_at_ - line_at_, 1);
  const std::int64_t into = std::clamp<std::int64_t>(time - line_at_, 0, line_cycles);
  return line_clock_ + into * line_clocks_ / line_cycles;
}

bool Video::run_to(std::int64_t time) {
  while (time >= next_line_at_) {
    start_line();
  }
  return std::exchange(frame_done_, false);
}

void Video::start_line() {
  constexpr int kFewestWords = 20; // while the chip hasn't been told a line's length that can be one
  constexpr int kMostWords = 256;
  line_clock_ += line_clocks_;
  line_at_ = next_line_at_;
  if (++line_ >= lines_) {
    line_ = 0;
    start_field();
  }
  line_clocks_ = 2 * std::clamp(gdc_.timing().words_per_line(), kFewestWords, kMostWords);
  const std::int64_t length = kFrameCycles + line_fraction_;
  next_line_at_ += length / lines_;
  line_fraction_ = length % lines_;
  gdc_.begin_line(line_clock_, line_ >= gdc_.timing().active_lines);
  if (line_ < kHeight) {
    draw_line(line_);
  } else if (line_ == kHeight) {
    frame_done_ = true;
  }
}

void Video::start_field() {
  measure();
  line_fraction_ = 0;
  gdc_.begin_field();
  repeats_ = 0;
  ++fields_;
  if (++cursor_fields_ > gdc_.cursor().blink_rate) {
    cursor_fields_ = 0;
    cursor_phase_ = !cursor_phase_;
  }
}

// How many lines a field has, as the uPD7220 has been set up; or a likely number, while that makes no picture.
void Video::measure() {
  const int lines = gdc_.timing().lines_per_field();
  lines_ = lines > kHeight && lines < kMostLines ? lines : kDefaultLines;
}

// ---- the picture ----

void Video::draw_line(int y) {
  const auto out = std::span(pixels_).subspan(static_cast<std::size_t>(y) * kWidth, kWidth);
  if (y >= gdc_.timing().active_lines) {
    std::ranges::fill(out, kBlack);
    return;
  }
  if (repeats_ > 0) {
    --repeats_;
  } else {
    shown_ = gdc_.next_line();
    repeats_ = gdc_.display_zoom();
  }
  if (!gdc_.display_enabled()) {
    std::ranges::fill(out, kBlack);
  } else if (shown_.image || (gdc_.timing().mode & 0x22) == 0x02) { // a graphics partition, or the graphics mode
    draw_image(out, shown_);
  } else {
    draw_text(out, shown_);
  }
}

// A character is a word: its code in the low byte, of which the ROM has 128 shapes of 16 lines, and its attributes in
// the high byte.
void Video::draw_text(std::span<std::uint32_t> out, const Gdc::Line& line) const {
  const auto cursor = gdc_.cursor();
  const bool cursor_here = cursor.displayed && (!cursor.blinks || cursor_phase_) && line.raster >= cursor.top &&
                           line.raster <= cursor.bottom;
  const bool blinked_out = (fields_ & 0x10) != 0;
  std::size_t at = 0;
  for (int column = 0; column < kColumns && at < out.size(); ++column) {
    const std::uint32_t address = (line.address + static_cast<std::uint32_t>(column)) & address_mask_;
    const auto word = memory_[address];
    const int attribute = word >> 8;
    int dots = 0;
    if (line.raster < kGlyphLines) {
      dots =
          font_[static_cast<std::size_t>(word & (kGlyphs - 1)) * kGlyphLines + static_cast<std::size_t>(line.raster)];
      if ((attribute & kBlink) != 0 && blinked_out) {
        dots = 0;
      }
    }
    if (cursor_here && (cursor.address & address_mask_) == address) {
      dots ^= 0xFF;
    }
    std::uint32_t ink = ink_;
    std::uint32_t paper = kBlack;
    if (colour_) {
      ink = kBlack | ((attribute & kInkRed) != 0 ? kRed : 0U) | ((attribute & kInkGreen) != 0 ? kGreen : 0U) |
            ((attribute & kInkBlue) != 0 ? kBlue : 0U);
      paper = kBlack | ((attribute & kPaperRedOff) != 0 ? 0U : kRed) |
              ((attribute & kPaperGreenOff) != 0 ? 0U : kGreen) | ((attribute & kPaperBlueOff) != 0 ? 0U : kBlue);
    } else if ((attribute & kReverse) != 0) {
      std::swap(ink, paper);
    }
    for (int dot = 0; dot < 8; ++dot) {
      out[at++] = (dots >> dot & 1) != 0 ? ink : paper;
    }
  }
}

// A word is sixteen dots. The colour board shows its three planes together.
void Video::draw_image(std::span<std::uint32_t> out, const Gdc::Line& line) const {
  std::size_t at = 0;
  for (std::uint32_t column = 0; at < out.size(); ++column) {
    const std::size_t address = (line.address + column) & (kPlaneWords - 1);
    const int green = memory_[kGreenPlane + address];
    const int red = colour_ ? memory_[kRedPlane + address] : 0;
    const int blue = colour_ ? memory_[kBluePlane + address] : 0;
    for (int dot = 0; dot < 16 && at < out.size(); ++dot) {
      std::uint32_t pixel = kBlack;
      if (colour_) {
        pixel |= (green >> dot & 1) != 0 ? kGreen : 0U;
        pixel |= (red >> dot & 1) != 0 ? kRed : 0U;
        pixel |= (blue >> dot & 1) != 0 ? kBlue : 0U;
      } else if ((green >> dot & 1) != 0) {
        pixel = ink_;
      }
      out[at++] = pixel;
    }
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    gdc_.sync_state(archive);
    archive.sync("lines", lines_);
    archive.sync("line", line_);
    archive.sync("line_at", line_at_);
    archive.sync("next_line_at", next_line_at_);
    archive.sync("line_fraction", line_fraction_);
    archive.sync("line_clock", line_clock_);
    archive.sync("line_clocks", line_clocks_);
    archive.sync("shown_address", shown_.address);
    archive.sync("shown_raster", shown_.raster);
    archive.sync("shown_image", shown_.image);
    archive.sync("repeats", repeats_);
    archive.sync("fields", fields_);
    archive.sync("cursor_fields", cursor_fields_);
    archive.sync("cursor_phase", cursor_phase_);
    archive.sync_array("memory", std::span(memory_));
  });
}

} // namespace vitrine::cores::dmv

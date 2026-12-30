// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/epson_qx/video/qx_gdc_cards.cpp (BSD-3-Clause, copyright-holders Mariusz Wojcieszek,
//               Angelo Salese, Brian Johnson)

#include "cores/qx10/graphics.h"

#include "devices/video/upd7220/upd7220_impl.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::qx10 {
namespace {

// The dot clock is 16.67 MHz and the CPU's 3.9936: 41675 dots in 9984 of its cycles.
constexpr std::int64_t kDotHz = 16'670'000;
constexpr std::int64_t kDots = 41'675;
constexpr std::int64_t kCycles = 9'984;

// One of the uPD7220's display words is a character of 8 dots on the monochrome card, and 16 dots on the colour card.
constexpr int kMonochromeWordDots = 8;
constexpr int kColourWordDots = 16;
constexpr int kClocksPerWord = 2;

constexpr int kColumns = 80;
constexpr int kGlyphLines = 16;

// The high byte of a character's word.
constexpr int kBright = 0x04;
constexpr int kReverse = 0x08;
constexpr int kBlink = 0x80;

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kPlaneMask = 0xFFFF;

int word_dots(bool colour) { return colour ? kColourWordDots : kMonochromeWordDots; }

} // namespace

GraphicsCard::GraphicsCard(Kind kind, std::vector<std::uint8_t> font)
    : kind_(kind), font_(std::move(font)), memory_(kPlaneWords * (kind == Kind::kColour ? 3 : 1)),
      pixels_(static_cast<std::size_t>(kWidth) * kHeight, kBlack), gdc_(*this) {
  measure();
  line_ = kHeight; // a frame ends as the picture does
  set_phosphor(0xFF009F00, 0xFF00FF00);
}

void GraphicsCard::reset() {
  gdc_.reset();
  zoom_ = 0;
  bank_ = 1;
  plane_ = 0;
}

void GraphicsCard::set_phosphor(std::uint32_t normal, std::uint32_t bright) { ink_ = {kBlack, normal, bright}; }

std::span<std::uint8_t> GraphicsCard::memory() {
  return {reinterpret_cast<std::uint8_t*>(memory_.data()), memory_.size() * sizeof(std::uint16_t)};
}

Rational GraphicsCard::refresh_rate() const {
  return Rational{static_cast<std::uint64_t>(kDotHz),
                  static_cast<std::uint64_t>(dots_per_line_) * static_cast<std::uint64_t>(lines_)};
}

// ---- the ports ----

std::uint8_t GraphicsCard::read(int port, std::int64_t time) {
  const bool colour = kind_ == Kind::kColour;
  switch (port) {
  case 0x2C: // which card this is
    return colour ? 1 : 0;
  case 0x2D:
    return colour ? bank_ : 0xFF;
  case 0x38:
    gdc_.run_to(gdc_clock(time));
    return status(time);
  case 0x39:
    gdc_.run_to(gdc_clock(time));
    return gdc_.read_data();
  default:
    return 0xFF; // 3B, the light pen's latch, among them
  }
}

void GraphicsCard::write(int port, std::uint8_t value, std::int64_t time) {
  gdc_.run_to(gdc_clock(time));
  switch (port) {
  case 0x2D:
    // The plane that the uPD7220 draws in: bit 0 blue, 1 green, 2 red.
    if (kind_ == Kind::kColour) {
      bank_ = value;
      if ((value & 0x01) != 0) {
        plane_ = 0;
      } else if ((value & 0x02) != 0) {
        plane_ = 1;
      } else if ((value & 0x04) != 0) {
        plane_ = 2;
      }
    }
    break;
  case 0x38:
    gdc_.write_parameter(value);
    break;
  case 0x39:
    gdc_.write_command(value);
    break;
  case 0x3A:
    zoom_ = value & 0x0F;
    break;
  default:
    break;
  }
}

std::uint8_t GraphicsCard::status(std::int64_t time) const {
  const auto& timing = gdc_.timing();
  const int sync_line = timing.active_lines + timing.vertical_front;
  int value = gdc_.status();
  if (line_ >= sync_line && line_ < sync_line + timing.vertical_sync) {
    value |= Gdc::kVerticalSync;
  }
  if ((time - line_at_) * kDots / kCycles >= kWidth) {
    value |= Gdc::kHorizontalBlank;
  }
  return static_cast<std::uint8_t>(value);
}

// ---- the uPD7220's memory: bit 0 of a word is its leftmost dot ----

std::uint16_t GraphicsCard::gdc_read(std::uint32_t address) const {
  return memory_[static_cast<std::size_t>(plane_) * kPlaneWords + (address & kPlaneMask)];
}

void GraphicsCard::gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
  auto& word = memory_[static_cast<std::size_t>(plane_) * kPlaneWords + (address & kPlaneMask)];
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

std::int64_t GraphicsCard::gdc_clock(std::int64_t time) const {
  return time * kDots / (kCycles * word_dots(kind_ == Kind::kColour) / kClocksPerWord);
}

bool GraphicsCard::run_to(std::int64_t time) {
  while (time >= next_line_at_) {
    start_line();
  }
  return std::exchange(frame_done_, false);
}

void GraphicsCard::start_line() {
  line_at_ = next_line_at_;
  if (++line_ >= lines_) {
    line_ = 0;
    start_field();
  }
  gdc_.begin_line(gdc_clock(line_at_), line_ >= gdc_.timing().active_lines);
  if (line_ < kHeight) {
    draw_line(line_);
  } else if (line_ == kHeight) {
    frame_done_ = true;
  }
  const std::int64_t length = dots_per_line_ * kCycles + line_fraction_;
  next_line_at_ += length / kDots;
  line_fraction_ = length % kDots;
}

void GraphicsCard::start_field() {
  measure();
  gdc_.begin_field();
  repeats_ = 0;
  ++fields_;
  if (++cursor_fields_ > gdc_.cursor().blink_rate) {
    cursor_fields_ = 0;
    cursor_phase_ = !cursor_phase_;
  }
}

// The size of the raster, as the uPD7220 has been set up; or as the ROM does it, while that makes no picture.
void GraphicsCard::measure() {
  constexpr int kRomDots = 872;
  constexpr int kRomLines = 421;
  constexpr int kMostDots = 1600;
  constexpr int kMostLines = 1000;
  const auto& timing = gdc_.timing();
  const int dots = timing.words_per_line() * word_dots(kind_ == Kind::kColour);
  const int lines = timing.lines_per_field();
  const bool sound = dots > kWidth && dots < kMostDots && lines > kHeight && lines < kMostLines;
  dots_per_line_ = sound ? dots : kRomDots;
  lines_ = sound ? lines : kRomLines;
}

// ---- the picture ----

void GraphicsCard::draw_line(int y) {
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
  } else if (shown_.image || (gdc_.timing().mode & 0x22) == 0x02) {
    draw_image(out, shown_);
  } else {
    draw_text(out, shown_);
  }
}

void GraphicsCard::draw_text(std::span<std::uint32_t> out, const Gdc::Line& line) const {
  const auto cursor = gdc_.cursor();
  const bool cursor_here = cursor.displayed && (!cursor.blinks || cursor_phase_) && line.raster >= cursor.top &&
                           line.raster <= cursor.bottom;
  const bool blinked_out = (fields_ & 0x10) != 0;
  const int zoom = zoom_ + 1;
  std::size_t at = 0;
  for (int column = 0; column < kColumns && at < out.size(); ++column) {
    const std::uint32_t address = (line.address + static_cast<std::uint32_t>(column)) & kPlaneMask;
    const auto word = memory_[address];
    const int attribute = word >> 8;
    int dots = 0;
    if (line.raster < kGlyphLines) {
      dots = font_[static_cast<std::size_t>(word & 0xFF) * kGlyphLines + static_cast<std::size_t>(line.raster)];
      if ((attribute & kReverse) != 0) {
        dots ^= 0xFF;
      }
      if (cursor_here && (cursor.address & kPlaneMask) == address) {
        dots ^= 0xFF;
      }
      if ((attribute & kBlink) != 0 && blinked_out) {
        dots = 0;
      }
    }
    const auto ink = kind_ == Kind::kColour ? std::uint32_t{0xFF0000FF} : ink_[(attribute & kBright) != 0 ? 2 : 1];
    for (int dot = 0; dot < 8; ++dot) {
      const auto colour = (dots >> dot & 1) != 0 ? ink : kBlack;
      for (int repeat = 0; repeat < zoom && at < out.size(); ++repeat) {
        out[at++] = colour;
      }
    }
  }
}

void GraphicsCard::draw_image(std::span<std::uint32_t> out, const Gdc::Line& line) const {
  const int zoom = zoom_ + 1;
  std::size_t at = 0;
  for (std::uint32_t column = 0; at < out.size(); ++column) {
    const std::size_t address = (line.address + column) & kPlaneMask;
    const int first = memory_[address];
    const int second = kind_ == Kind::kColour ? memory_[kPlaneWords + address] : 0;
    const int third = kind_ == Kind::kColour ? memory_[2 * kPlaneWords + address] : 0;
    for (int dot = 0; dot < 16; ++dot) {
      std::uint32_t colour = kBlack;
      if (kind_ == Kind::kColour) {
        colour |= (first >> dot & 1) != 0 ? 0x0000FFU : 0U;
        colour |= (second >> dot & 1) != 0 ? 0x00FF00U : 0U;
        colour |= (third >> dot & 1) != 0 ? 0xFF0000U : 0U;
      } else if ((first >> dot & 1) != 0) {
        colour = ink_[1];
      }
      for (int repeat = 0; repeat < zoom && at < out.size(); ++repeat) {
        out[at++] = colour;
      }
    }
  }
}

void GraphicsCard::sync_state(emu::StateArchive& archive) {
  archive.section("graphics", 1, [&] {
    gdc_.sync_state(archive);
    archive.sync("zoom", zoom_);
    archive.sync("bank", bank_);
    archive.sync("plane", plane_);
    archive.sync("dots_per_line", dots_per_line_);
    archive.sync("lines", lines_);
    archive.sync("line", line_);
    archive.sync("line_at", line_at_);
    archive.sync("next_line_at", next_line_at_);
    archive.sync("line_fraction", line_fraction_);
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

} // namespace vitrine::cores::qx10

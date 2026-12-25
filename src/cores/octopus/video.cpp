// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/octopus/video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::octopus {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000;

// The control register's other bits.
constexpr std::uint8_t kSlowDots = 0x01; // 16 MHz, not 17.6
constexpr std::uint8_t kWhiteCursor = 0x40;

// An attribute's bits. The first two are the same in colour.
constexpr std::uint8_t kBlink = 0x80;
constexpr std::uint8_t kUnderline = 0x08;
constexpr std::uint8_t kReverse = 0x20;
constexpr std::uint8_t kHighlight = 0x04;
constexpr std::uint8_t kGreyPaper = 0x02;
constexpr std::uint8_t kBlank = 0x01;

// What the SCB2675's two outputs make on a monitor of one colour, of 255.
constexpr int kGreyLevel = 85;
constexpr int kNormalLevel = 170;
constexpr int kBrightLevel = 255;

} // namespace

Video::Video()
    : drawing_(static_cast<std::size_t>(kMaximumWidth) * kMaximumHeight, kBlack),
      shown_(static_cast<std::size_t>(kMaximumWidth) * kMaximumHeight, kBlack) {}

void Video::reset() {
  avdc_.reset();
  control_ = 0;
}

void Video::set_monitor(Monitor monitor) { monitor_ = monitor; }

emu::VideoView Video::view() const {
  constexpr int kVirtualWidth = 640;
  constexpr int kVirtualHeight = 480;
  return {shown_.data(), shown_width_, shown_height_, kMaximumWidth, kVirtualWidth, kVirtualHeight};
}

std::uint8_t Video::read(int port) const {
  constexpr std::uint8_t kOwnMonitor = 0x01; // a link says that it isn't a television
  switch (port & 15) {
  case 8:
    return control_;
  case 9:
    return avdc_.character();
  case 10:
    return avdc_.attributes();
  case 15:
    return kOwnMonitor;
  default:
    return (port & 8) == 0 ? avdc_.read(port & 7) : std::uint8_t{0xFF};
  }
}

void Video::write(int port, std::uint8_t value) {
  switch (port & 15) {
  case 8:
    control_ = value;
    break;
  case 9:
    avdc_.write_character(value);
    break;
  case 10:
    avdc_.write_attributes(value);
    break;
  default:
    if ((port & 8) == 0) {
      avdc_.write(port & 7, value, *this);
    }
    break;
  }
}

int Video::character_dots() const {
  constexpr std::array<int, 4> kDots = {10, 6, 8, 9};
  return kDots[control_ >> 4 & 3];
}

int Video::character_units() const { return character_dots() * ((control_ & kSlowDots) != 0 ? 11 : 10); }

void Video::run_to(std::int64_t time) {
  constexpr std::int64_t kShortestLine = 100; // characters: the chip may not have been set up
  while (event_ <= time * kUnits) {
    const auto unit = std::int64_t{character_units()};
    if (line_ended_) {
      line_ended_ = false;
      line_at_ = event_;
      avdc_.start_line(*this);
      const bool drawn = avdc_.line() >= 0;
      if (!drawn && in_picture_) {
        finish_frame();
      }
      in_picture_ = drawn;
      event_ = line_at_ + unit * std::min<std::int64_t>(avdc_.columns(), kShortestLine - 1);
    } else {
      line_ended_ = true;
      avdc_.end_line(*this);
      event_ = line_at_ + unit * std::max<std::int64_t>(avdc_.characters_per_line(), kShortestLine);
    }
  }
}

std::uint16_t Video::avdc_read(std::uint16_t address) const {
  const std::size_t cell = address % kCells;
  return static_cast<std::uint16_t>(memory_[cell] | memory_[kCells + cell] << 8);
}

void Video::avdc_write(std::uint16_t address, std::uint16_t value) {
  const std::size_t cell = address % kCells;
  memory_[cell] = static_cast<std::uint8_t>(value);
  memory_[kCells + cell] = static_cast<std::uint8_t>(value >> 8);
}

// The picture is whole: it goes to the screen, and the next one starts black, as it stays where the chip is told to
// show nothing.
void Video::finish_frame() {
  shown_width_ = std::clamp(avdc_.columns() * character_dots(), 1, kMaximumWidth);
  shown_height_ = std::clamp(avdc_.active_lines(), 1, kMaximumHeight);
  drawing_.swap(shown_);
  std::ranges::fill(drawing_, kBlack);
}

std::uint32_t Video::ink(int level) const {
  constexpr std::array<std::array<int, 3>, 4> kPhosphors = {{
      {255, 255, 255}, // a colour monitor's white
      {255, 255, 255},
      {86, 255, 118},
      {255, 184, 64},
  }};
  std::uint32_t colour = 0xFF;
  for (const int part : kPhosphors[static_cast<std::size_t>(monitor_)]) {
    colour = colour << 8 | static_cast<std::uint32_t>(part * level / 255);
  }
  return colour;
}

// The SCB2675's part.
void Video::avdc_character(int column, int line, const devices::Scn2674Character& character) {
  const int width = character_dots();
  if (line >= kMaximumHeight || (column + 1) * width > kMaximumWidth) {
    return;
  }
  const auto attributes = character.attributes;
  const auto has = [attributes](std::uint8_t bit) { return (attributes & bit) != 0; };

  // The first dot is bit 0, and the last is there again where a character is wider than 8.
  unsigned dots = font_[static_cast<std::size_t>(character.code) << 4 | static_cast<std::size_t>(character.scan & 15)];
  dots |= (dots & 0x80) != 0 ? 0x300 : 0;
  if (character.double_width) { // each is in memory twice, and shows one half of itself
    const unsigned half = (column & 1) != 0 ? dots >> width / 2 : dots;
    dots = 0;
    for (int dot = 0; dot < width; ++dot) {
      dots |= (half >> dot / 2 & 1) << dot;
    }
  }
  if (has(kUnderline) && character.underline) {
    dots = ~0u;
  }
  if (has(kBlink) && character.blink) {
    dots = 0;
  }

  std::uint32_t lit = 0;
  std::uint32_t dark = 0;
  if ((control_ & kMonochrome) == 0) {
    const auto colour = [this](int rgb) {
      const auto part = [rgb](int bit) { return (rgb & bit) != 0 ? 0xFFu : 0u; };
      constexpr std::array<int, 8> kGreys = {0, 28, 150, 178, 77, 105, 227, 255}; // on a monitor of one colour
      return monitor_ == Monitor::kColour ? kBlack | part(4) << 16 | part(2) << 8 | part(1)
                                          : ink(kGreys[static_cast<std::size_t>(rgb)]);
    };
    lit = colour(attributes & 7);
    dark = colour(attributes >> 4 & 7);
    if (character.cursor && (control_ & kWhiteCursor) != 0) {
      dots = ~0u;
      lit = colour(7);
    } else if (character.cursor) {
      dots = ~dots;
    }
  } else {
    lit = ink(has(kHighlight) ? kBrightLevel : kNormalLevel);
    dark = ink(has(kGreyPaper) ? kGreyLevel : 0);
    lit = has(kBlank) ? dark : lit;
    if (has(kReverse) != character.cursor) {
      std::swap(lit, dark);
    }
  }
  std::uint32_t* out =
      drawing_.data() + static_cast<std::ptrdiff_t>(line) * kMaximumWidth + static_cast<std::ptrdiff_t>(column) * width;
  for (int dot = 0; dot < width; ++dot) {
    out[dot] = (dots >> dot & 1) != 0 ? lit : dark;
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("octopus_video", 1, [&] {
    avdc_.sync_state(archive);
    archive.sync_array("font", std::span(font_));
    archive.sync_array("memory", std::span(memory_));
    archive.sync("control", control_);
    archive.sync("event", event_);
    archive.sync("line_at", line_at_);
    archive.sync("line_ended", line_ended_);
    archive.sync("in_picture", in_picture_);
    archive.sync_array("drawing", std::span(drawing_));
    archive.sync_array("shown", std::span(shown_));
    archive.sync("shown_width", shown_width_);
    archive.sync("shown_height", shown_height_);
  });
}

} // namespace vitrine::cores::octopus

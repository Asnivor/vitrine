// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nicola Salmoria, Mike Coates, Frank Palazzolo, Aaron Giles
// Derived from: MAME @ db241df3f0 src/mame/bally/astrocde_v.cpp (the magic functions and the palette's formula)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/astrocade/astrocade_video.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// The magic register.
constexpr std::uint8_t kShift = 0x03; // by 0 to 3 pixels to the right
constexpr std::uint8_t kRotate = 0x04;
constexpr std::uint8_t kExpand = 0x08;
constexpr std::uint8_t kOr = 0x10;
constexpr std::uint8_t kXor = 0x20;
constexpr std::uint8_t kFlop = 0x40;

// The interrupt mode register.
constexpr std::uint8_t kPenDiscards = 0x01;
constexpr std::uint8_t kPenEnabled = 0x02;
constexpr std::uint8_t kLineDiscards = 0x04;
constexpr std::uint8_t kLineEnabled = 0x08;
constexpr std::uint8_t kPenEnabledInBlanking = 0x10; // the arcade boards' addition

// The Nutting Manual: subtract 8 from the horizontal feedback to get the dot.
constexpr int kPenDelay = 8;

constexpr std::uint8_t kFourPixels = 0x55; // times a colour: that colour in all four

// The colours of the 256 register values. Bits 3-7 are one of 32 hues, spaced evenly round the colour circle but for
// the first, which is grey; bits 0-2 are the brightness.
constexpr int kUnit = 1000;
constexpr int kHues = 32;
constexpr std::array<int, kHues / 4 + 1> kSines = {0, 195, 383, 556, 707, 831, 924, 981, 1000}; // of the first quarter

constexpr int sine(int hue) {
  constexpr int kQuarter = kHues / 4;
  const int part = hue % kQuarter;
  switch ((hue / kQuarter) % 4) {
  case 0:
    return kSines[static_cast<std::size_t>(part)];
  case 1:
    return kSines[static_cast<std::size_t>(kQuarter - part)];
  case 2:
    return -kSines[static_cast<std::size_t>(part)];
  default:
    return -kSines[static_cast<std::size_t>(kQuarter - part)];
  }
}

std::uint32_t colour(int value) {
  const int hue = value >> 3;
  const int brightness = (value & 7) * 2 * kUnit / 15;
  const int red_difference = hue == 0 ? 0 : sine(hue) * 750 / kUnit;
  const int blue_difference = hue == 0 ? 0 : sine(hue + kHues / 4) * 1150 / kUnit;
  const auto level = [](int part) { return static_cast<std::uint32_t>(std::clamp(part * 255 / kUnit, 0, 255)); };
  const std::uint32_t red = level(brightness + red_difference);
  const std::uint32_t blue = level(brightness + blue_difference);
  // Y = 0.299 R + 0.587 G + 0.114 B
  const std::uint32_t green = level(brightness - (299 * red_difference + 114 * blue_difference) / 587);
  return 0xFF000000u | red << 16 | green << 8 | blue;
}

} // namespace

AstrocadeVideo::AstrocadeVideo(std::span<std::uint8_t, kRamSize> ram) : ram_(ram) {
  for (std::size_t value = 0; value < palette_.size(); ++value) {
    palette_[value] = colour(static_cast<int>(value));
  }
  framebuffer_.fill(0xFF000000u);
}

void AstrocadeVideo::reset() {
  colours_.fill(0);
  boundary_ = 0;
  background_ = 0;
  blank_line_ = 0;
  shifter_ = 0;
  write_port(kMagic, 0);
  expand_.fill(0);
  rotate_.fill(0);
  intercept_ = 0;
  feedback_ = 0;
  interrupt_mode_ = 0;
  interrupt_line_ = 0;
  clear_requests();
  pen_line_ = 0;
  pen_dot_ = 0;
}

// ---- registers ----

void AstrocadeVideo::write_port(std::uint16_t port, std::uint8_t value) {
  const std::uint8_t reg = port & 0x0F;
  switch (reg) {
  case kResolution:
    break;
  case kBoundary:
    boundary_ = (value & 0x3F) * kByteDots;
    background_ = static_cast<std::uint8_t>((value >> 6) * kFourPixels);
    break;
  case kVerticalBlank:
    blank_line_ = value;
    break;
  case kColourBlock:
    colours_[static_cast<std::size_t>((port >> 8) & 7)] = value;
    break;
  case kMagic:
    // a write starts every function's sequence afresh
    magic_ = value;
    expand_low_ = false;
    rotate_count_ = 0;
    previous_ = 0;
    break;
  // Each of the interrupt registers takes the waiting requests away.
  case kFeedback:
    feedback_ = value;
    clear_requests();
    break;
  case kInterruptMode:
    interrupt_mode_ = value;
    clear_requests();
    break;
  case kInterruptLine:
    interrupt_line_ = value;
    clear_requests();
    break;
  default:
    colours_[reg & 7] = value;
    break;
  }
}

std::uint8_t AstrocadeVideo::read_port(std::uint8_t port) {
  switch (port & 0x0F) {
  case kIntercept: {
    const std::uint8_t value = intercept_;
    intercept_ = 0;
    return value;
  }
  case kLightPenLine:
    return pen_line_;
  case kLightPenDot:
    return pen_dot_;
  default:
    return 0xFF;
  }
}

void AstrocadeVideo::write_expand(std::uint8_t value) {
  expand_[0] = value & 3;
  expand_[1] = (value >> 2) & 3;
}

// ---- the magic functions: expand, then rotate or shift, then flop, then OR or XOR ----

void AstrocadeVideo::magic_write(std::uint16_t address, std::uint8_t value) {
  std::uint8_t data = value;
  if ((magic_ & kExpand) != 0) {
    // half of the byte, the upper one first: each bit becomes a pixel of one of two colours
    const int half = expand_low_ ? data & 0x0F : data >> 4;
    expand_low_ = !expand_low_;
    int pixels = 0;
    for (int bit = 3; bit >= 0; --bit) {
      pixels = pixels << 2 | expand_[static_cast<std::size_t>((half >> bit) & 1)];
    }
    data = static_cast<std::uint8_t>(pixels);
  }

  if ((magic_ & kRotate) != 0) {
    // four writes fill a block of 4 x 4 pixels; the next four take its columns out as rows
    const int step = rotate_count_;
    rotate_count_ = (rotate_count_ + 1) % (2 * kRotateBytes);
    if (step < kRotateBytes) {
      rotate_[static_cast<std::size_t>(step)] = data;
      return;
    }
    const int shift = 2 * (2 * kRotateBytes - 1 - step);
    int pixels = 0;
    for (int row = kRotateBytes - 1; row >= 0; --row) {
      pixels = pixels << 2 | ((rotate_[static_cast<std::size_t>(row)] >> shift) & 3);
    }
    data = static_cast<std::uint8_t>(pixels);
  } else {
    // pixels shifted out of one byte go into the next
    const int shift = 2 * (magic_ & kShift);
    const std::uint8_t shifted = static_cast<std::uint8_t>((data >> shift) | (previous_ << (8 - shift)));
    previous_ = data;
    data = shifted;
  }

  if ((magic_ & kFlop) != 0) {
    data = static_cast<std::uint8_t>((data >> 6) | ((data >> 2) & 0x0C) | ((data << 2) & 0x30) | (data << 6));
  }

  if (address >= kRamSize) {
    return; // the RAM's own address lines: nothing is there on this machine
  }
  std::uint8_t& cell = ram_[address];
  if ((magic_ & (kOr | kXor)) != 0) {
    // Pixels written over pixels: bits 4-7 for this write, 0-3 for any since the register was read.
    intercept_ &= 0x0F;
    for (int pixel = 0; pixel < 4; ++pixel) {
      const int mask = 0xC0 >> (2 * pixel);
      if ((cell & mask) != 0 && (data & mask) != 0) {
        intercept_ = static_cast<std::uint8_t>(intercept_ | 0x11 << pixel);
      }
    }
    data = static_cast<std::uint8_t>((magic_ & kOr) != 0 ? data | cell : data ^ cell);
  }
  cell = data;
}

// ---- the picture ----

bool AstrocadeVideo::fetches_at(int dot) {
  const int line = dot / kLineDots - kTopBorder;
  const int column = dot % kLineDots - kLeftBorder;
  // a byte lasts two of the CPU's cycles, and its fetch takes one
  return line >= 0 && line < kPictureLines && column >= 0 && column < kPictureDots && column % kByteDots < kByteDots / 2;
}

void AstrocadeVideo::run_to(int dot) {
  const int line_now = std::min(dot / kLineDots, kVisibleLines);
  const int pixels_now = line_now == kVisibleLines ? 0 : std::min((dot % kLineDots + 1) / kDotWidth, kPixels);
  const int end = line_now * kPixels + pixels_now;
  while (drawn_ < end) {
    const int line = drawn_ / kPixels - kTopBorder;
    const int column = (drawn_ % kPixels) * kDotWidth - kLeftBorder;
    const bool in_picture = column >= 0 && column < kPictureDots && line >= 0 && line < kPictureLines;
    int pixel = background_ & 3;
    if (in_picture) {
      if (column % kByteDots == 0) {
        const int address = (line / 2) * kBytesPerRow + column / kByteDots;
        shifter_ = line < blank_line_ ? ram_[static_cast<std::size_t>(address)] : background_;
      }
      pixel = shifter_ >> 6;
      shifter_ = static_cast<std::uint8_t>(shifter_ << 2);
    }
    const int side = column < boundary_ ? 4 : 0;
    framebuffer_[static_cast<std::size_t>(drawn_)] = palette_[colours_[static_cast<std::size_t>(side + pixel)]];
    ++drawn_;
  }
}

// ---- interrupts ----

void AstrocadeVideo::clear_requests() {
  line_request_ = {};
  pen_request_ = {};
}

void AstrocadeVideo::sync(emu::StateArchive& archive, const char* name, Request& request) {
  archive.section(name, 1, [&] {
    archive.sync("waiting", request.waiting);
    archive.sync("discard", request.discard);
    archive.sync("seen", request.seen);
  });
}

void AstrocadeVideo::line_end(int line) {
  const int picture_line = (line - kTopBorder + kLines) % kLines;
  if ((interrupt_mode_ & kLineEnabled) != 0 && picture_line == interrupt_line_) {
    line_request_ = {.waiting = true, .discard = (interrupt_mode_ & kLineDiscards) != 0};
  }
}

void AstrocadeVideo::light_pen(int dot) {
  if ((interrupt_mode_ & (kPenEnabled | kPenEnabledInBlanking)) == 0) {
    return;
  }
  const int line = (dot / kLineDots - kTopBorder + kLines) % kLines;
  const int column = dot % kLineDots - kLeftBorder;
  pen_line_ = static_cast<std::uint8_t>(line & 0xFE);
  pen_dot_ = static_cast<std::uint8_t>(column / kDotWidth + kPenDelay);
  pen_request_ = {.waiting = true, .discard = (interrupt_mode_ & kPenDiscards) != 0};
}

void AstrocadeVideo::sync_state(emu::StateArchive& archive) {
  archive.section("astrocade_video", 1, [&] {
    archive.sync("drawn", drawn_);
    archive.sync_array("colours", std::span(colours_));
    archive.sync("boundary", boundary_);
    archive.sync("background", background_);
    archive.sync("blank_line", blank_line_);
    archive.sync("shifter", shifter_);
    archive.sync("magic", magic_);
    archive.sync_array("expand", std::span(expand_));
    archive.sync("expand_low", expand_low_);
    archive.sync("rotate_count", rotate_count_);
    archive.sync_array("rotate", std::span(rotate_));
    archive.sync("previous", previous_);
    archive.sync("intercept", intercept_);
    archive.sync("feedback", feedback_);
    archive.sync("interrupt_mode", interrupt_mode_);
    archive.sync("interrupt_line", interrupt_line_);
    sync(archive, "line_request", line_request_);
    sync(archive, "pen_request", pen_request_);
    archive.sync("pen_line", pen_line_);
    archive.sync("pen_dot", pen_dot_);
  });
}

} // namespace vitrine::devices

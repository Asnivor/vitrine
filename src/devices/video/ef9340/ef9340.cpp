// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/devices/video/ef9340_1.cpp, and src/mame/philips/odyssey2.cpp (how the RAM of
// characters is wired) Modifications: Copyright (C) 2026 Vitrine contributors.

#include "devices/video/ef9340/ef9340.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {
namespace {

// The control register's bits.
constexpr std::uint8_t kDisplay = 0x01;
constexpr std::uint8_t kBoxes = 0x02;
constexpr std::uint8_t kConceals = 0x04;
constexpr std::uint8_t kServiceRow = 0x08;
constexpr std::uint8_t kCursor = 0x10;
constexpr std::uint8_t kFiftyHertz = 0x40;
constexpr std::uint8_t kBlinks = 0x80;

constexpr std::uint8_t kZoom = 0x20; // in the origin

constexpr std::uint8_t kGraphics = 0x80; // in the attributes
constexpr std::uint8_t kInverse = 0x40;
constexpr std::uint8_t kWide = 0x20;
constexpr std::uint8_t kTall = 0x10;
constexpr std::uint8_t kSteady = 0x08;

constexpr std::uint8_t kExternalCode = 0x80;
constexpr std::uint8_t kFirstOwn = 0xA0; // 80h to 9Fh are delimiters

constexpr bool is_delimiter(std::uint8_t code) { return (code & 0xE0) == 0x80; }

// Each of the upper or lower four dots twice.
constexpr std::uint8_t widen(std::uint8_t shape, bool right) {
  int out = 0;
  for (int dot = 0; dot < 8; ++dot) {
    out |= (shape >> (dot / 2 + (right ? 4 : 0)) & 1) << dot;
  }
  return static_cast<std::uint8_t>(out);
}

} // namespace

Ef9340::Ef9340(std::vector<std::uint8_t> characters) : rom_(std::move(characters)) {
  if (rom_.size() != kCharacterRom) {
    throw std::runtime_error("The EF9341's character set has 2560 bytes.");
  }
}

void Ef9340::reset() {
  attributes_.fill(0);
  codes_.fill(0);
  external_.fill(0);
  a_ = b_ = 0;
  x_ = y_ = 0;
  mode_ = control_ = origin_ = 0;
  blink_count_ = 0;
  blink_ = lower_half_ = tall_ = false;
}

// ---- the CPU's side ----

// Where a character is in the memory of 1K: the service row and the last eight columns fill the gaps of 32 by 32.
std::size_t Ef9340::place(int x, int y) {
  constexpr int kService = 0x18;
  constexpr int kLastColumns = 0x20;
  const int at = (y & kService) == kService ? 0x318 | (x & 0x38) << 2 | (x & 7)
                 : (x & kLastColumns) != 0  ? 0x300 | (y & 7) << 5 | (y & 0x18) | (x & 7)
                                            : (y & 0x1F) << 5 | (x & 0x1F);
  return static_cast<std::size_t>(at) & (kPage - 1);
}

// The Videopac+'s RAM for shapes: the slice's upper lines and the code are folded into eleven.
std::size_t Ef9340::external_place(std::uint8_t attribute, std::uint8_t code, int slice) {
  const int latch = (attribute & 0x80) | (code & 0x7F);
  const int common = (latch & 0x1F) | (slice & 1) << 9 | (latch << 3 & 0x400);
  const int rest = (slice & 8) != 0 ? latch & 0x60 : (slice << 4 & 0x60) | (latch << 2 & 0x180);
  return static_cast<std::size_t>(common | rest);
}

std::uint8_t Ef9340::shape(std::uint8_t attribute, std::uint8_t code, int slice) const {
  if ((code & kExternalCode) != 0) {
    return external_[external_place(attribute, code, slice)];
  }
  return rom_[static_cast<std::size_t>(((attribute & kGraphics) | code) * kSlices + slice)];
}

void Ef9340::advance() {
  constexpr int kLineLength = 40;
  ++x_;
  if (x_ >= kLineLength && x_ % 8 == 0) {
    x_ = 0;
    y_ = static_cast<std::uint8_t>((y_ + 1) & 0x1F);
    if (y_ == kRows) {
      y_ = 0;
    }
  }
}

void Ef9340::next_slice() { mode_ = static_cast<std::uint8_t>((mode_ & 0xF0) | ((mode_ & 0x0F) + 1) % kSlices); }

void Ef9340::command(std::uint8_t code) {
  switch (code >> 5) {
  case 0:
    x_ = 0;
    y_ = a_ & 0x1F;
    break;
  case 1:
    y_ = a_ & 0x1F;
    break;
  case 2:
    x_ = a_ & 0x3F;
    break;
  case 3:
    advance();
    break;
  case 4:
    mode_ = a_;
    break;
  case 5:
    control_ = a_;
    break;
  case 6:
    origin_ = a_ & 0x3F;
    break;
  default:
    break;
  }
}

// What the mode asks for, once the second byte has been written or read.
void Ef9340::access(bool writes) {
  enum Mode { kWrite, kRead, kWriteHere, kReadHere, kWriteSlice, kReadSlice };
  const int mode = mode_ >> 5;
  const std::size_t at = place(x_, y_);
  const int slice = mode_ & 0x0F;
  if (writes) {
    if (mode == kWrite || mode == kWriteHere) {
      attributes_[at] = a_;
      codes_[at] = b_;
    } else if (mode == kWriteSlice) {
      if (codes_[at] >= kFirstOwn) {
        external_[external_place(attributes_[at], codes_[at], slice)] = a_;
      }
      next_slice();
    }
  } else if (mode == kRead || mode == kReadHere) {
    a_ = attributes_[at];
    b_ = codes_[at];
  } else if (mode == kReadSlice) {
    const bool there = codes_[at] >= kFirstOwn || (codes_[at] < kExternalCode && slice < kSlices);
    a_ = there ? shape(attributes_[at], codes_[at], slice) : std::uint8_t{0xFF};
    b_ = 0xFF;
    next_slice();
  }
  if (mode == (writes ? kWrite : kRead)) {
    advance();
  }
}

void Ef9340::write(bool to_command, bool second, std::uint8_t value) {
  if (!second) {
    a_ = value;
    return;
  }
  b_ = value;
  if (to_command) {
    command(value);
  } else {
    access(true);
  }
}

std::uint8_t Ef9340::read(bool from_command, bool second) {
  if (from_command) {
    return 0; // never busy: each access is over before the next one can come
  }
  const std::uint8_t value = second ? b_ : a_;
  if (second) {
    access(false);
  }
  return value;
}

// ---- the display ----

void Ef9340::begin_field() {
  constexpr int kFieldsAtFifty = 24;
  constexpr int kFieldsAtSixty = 32;
  if (++blink_count_ >= ((control_ & kFiftyHertz) != 0 ? kFieldsAtFifty : kFieldsAtSixty)) {
    blink_count_ = 0;
    blink_ = !blink_;
  }
  lower_half_ = false;
  tall_ = false;
}

void Ef9340::draw_line(int line, std::span<std::uint8_t, kWidth> dots) {
  constexpr int kLinesAtFifty = 250;
  constexpr int kLinesAtSixty = 210;
  constexpr int kService = 31;
  const int lines = (control_ & kFiftyHertz) != 0 ? kLinesAtFifty : kLinesAtSixty;
  if ((control_ & kDisplay) == 0 || line >= lines) {
    std::ranges::fill(dots, std::uint8_t{0});
    return;
  }
  if (line < kSlices) {
    if ((control_ & kServiceRow) != 0) {
      draw_row(kService, line, dots);
    } else {
      std::ranges::fill(dots, kSolid);
    }
    return;
  }
  const int zoom = (origin_ & kZoom) != 0 ? 2 : 1;
  const int down = line - kSlices;
  const int slice = down % (kSlices * zoom) / zoom;
  draw_row(((origin_ & 0x1F) + down / (kSlices * zoom)) % kRows, slice, dots);
  if ((down + 1) % (kSlices * zoom) == 0) {
    lower_half_ = tall_ && !lower_half_;
    tall_ = false;
  }
}

void Ef9340::draw_row(int row, int slice, std::span<std::uint8_t, kWidth> dots) {
  std::uint8_t ground = 0;
  bool concealed = false;
  bool boxed = (control_ & kBoxes) != 0;
  bool underlined = false;
  bool right_half = false;
  std::uint8_t wide_shape = 0;
  for (int column = 0; column < kColumns; ++column) {
    const std::size_t at = place(column, row);
    const std::uint8_t attribute = attributes_[at];
    const std::uint8_t code = codes_[at];
    const bool graphics = (attribute & kGraphics) != 0;
    const bool delimiter = is_delimiter(code);
    const auto ink = static_cast<std::uint8_t>(attribute & 7);
    const bool cursor = (control_ & kCursor) != 0 && column == x_ && row == y_;
    const bool blinks = (control_ & kBlinks) != 0;
    bool hidden = blinks && blink_;
    bool inverse = cursor && !hidden;
    bool wide = false;
    std::uint8_t line = 0xFF;
    if (graphics || delimiter) {
      if (graphics && !delimiter) {
        line = shape(attribute, code, slice);
      }
      if (!graphics || !delimiter) {
        ground = attribute >> 4 & 7;
      }
    } else {
      int from = slice;
      if ((attribute & kTall) != 0) {
        tall_ = true;
        from += lower_half_ ? kSlices : 0;
        from = from > 0 ? (from - 1) / 2 : 0;
      }
      constexpr int kUnderline = 9;
      line = from == kUnderline && underlined && (code & kExternalCode) == 0 ? std::uint8_t{0xFF}
                                                                             : shape(attribute, code, from);
      wide = (attribute & kWide) != 0;
      if (wide) {
        wide_shape = right_half ? wide_shape : line;
        line = widen(wide_shape, right_half);
      }
      if ((attribute & kInverse) != 0) {
        inverse = !inverse;
        hidden = blinks && !blink_;
      }
    }
    if (hidden && !cursor && !delimiter && (attribute & kSteady) == 0) {
      line = 0;
    }
    if (inverse) {
      line = static_cast<std::uint8_t>(~line);
    }
    right_half = wide && !right_half;
    for (int dot = 0; dot < kCharacterWidth; ++dot) {
      const std::uint8_t colour = concealed || boxed ? std::uint8_t{0} : (line >> dot & 1) != 0 ? ink : ground;
      dots[static_cast<std::size_t>(column * kCharacterWidth + dot)] =
          static_cast<std::uint8_t>(colour | (boxed ? 0 : kSolid));
    }
    if (delimiter && !graphics) { // it counts from the next character on
      concealed = (code & 1) != 0 && (control_ & kConceals) != 0;
      boxed = (code & 2) == 0 && (control_ & kBoxes) != 0;
      underlined = (code & 4) != 0;
    }
  }
}

void Ef9340::sync_state(emu::StateArchive& archive, const std::string& name) {
  archive.section(name, 1, [&] {
    archive.sync_array("attributes", std::span(attributes_));
    archive.sync_array("codes", std::span(codes_));
    archive.sync_array("external", std::span(external_));
    archive.sync("a", a_);
    archive.sync("b", b_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("mode", mode_);
    archive.sync("control", control_);
    archive.sync("origin", origin_);
    archive.sync("blink_count", blink_count_);
    archive.sync("blink", blink_);
    archive.sync("lower_half", lower_half_);
    archive.sync("tall", tall_);
  });
}

} // namespace vitrine::devices

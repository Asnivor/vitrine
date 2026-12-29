// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Phill Harvey-Smith, Carl
// Derived from: MAME @ db241df3f0 src/mame/rm/rmnimbus_v.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nimbus/video.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::nimbus {
namespace {

enum Port {
  kFirstUpdate = 0x10, // of the ports that move the counters, those from here on also write
  kScroll = 0x20,
  kUpdateMode = 0x22,
  kPens = 0x24,
  kMode = 0x26,
  kStatus = 0x28,
  kXCount = 0x2A,
  kYCount = 0x2C,
  kLastColours = 0x2E,
};

enum UpdateMode {
  kText40 = 0,
  kText80 = 1,
  kCoarsePixel = 2,
  kFinePixel = 3,
  kMasked = 4,
  kMoveRow = 5,
  kDirect = 6,
  kFinePixel2 = 7,
};
constexpr int kExclusiveOr = 0x08;

constexpr int kWide = 0x20;
constexpr int kLow = 0x40;

// The raster, in lines and in clocks of a line.
constexpr int kTallRows = 250;
constexpr int kLowRows = 200;
constexpr int kDisplayClocks = 320;
constexpr int kBlankFrom = 368;
constexpr int kBlankTo = 464;

// Two bits of brightness.
std::uint32_t level(int bits) { return static_cast<std::uint32_t>(bits) * 0x55; }

} // namespace

Video::Video()
    : memory_(static_cast<std::size_t>(kStride) * kRows), picture_(static_cast<std::size_t>(kWidth) * kHeight) {
  colours_.fill(0xFF000000);
}

void Video::reset() {
  x_ = 0;
  y_ = 0;
  scroll_ = 0;
  update_mode_ = 0;
  pens_ = 0;
  mode_ = 0;
}

// ---- the pixels ----

void Video::put(int x, int y, int value) {
  std::uint8_t& pixel = at(x, y);
  const int bits = value & 3;
  pixel = static_cast<std::uint8_t>((update_mode_ & kExclusiveOr) != 0 ? pixel ^ bits : bits);
}

void Video::put_coarse(int x, int y, int value) {
  put(x * 2, y, value >> 2);
  put(x * 2 + 1, y, value);
}

// `pixels` of them, `bits` each, the leftmost in the highest bits. One bit chooses between the two pens, whose upper
// halves are for the even pixels of the 640 and whose lower halves are for the odd ones.
void Video::put_line(int x, int y, unsigned data, int pixels, int bits) {
  x *= pixels;
  const unsigned mask = (1U << bits) - 1;
  for (int i = pixels - 1; i >= 0; --i) {
    int value = static_cast<int>(data & mask);
    if (bits == 1) {
      value = value != 0 ? pens_ & 0x0F : pens_ >> 4;
    }
    if (!fine()) {
      put_coarse(x + i, y, value);
    } else if (bits == 1) {
      put(x + i, y, ((x + i) & 1) != 0 ? value : value >> 2);
    } else {
      put(x + i, y, value);
    }
    data >>= bits;
  }
}

unsigned Video::get_line(int x, int y, int pixels, int bits) {
  x *= pixels;
  unsigned data = 0;
  for (int i = 0; i < pixels; ++i) {
    const int value = fine() ? at(x + i, y) : at((x + i) * 2, y) << 2 | at((x + i) * 2 + 1, y);
    data = data << bits | static_cast<unsigned>(value);
  }
  return data;
}

std::uint16_t Video::read_pixels() {
  const int mode = update_mode_ & 7;
  if (mode == kDirect) {
    return static_cast<std::uint16_t>(fine() ? get_line(x_, y_, 8, 2) : get_line(x_, y_, 4, 4));
  }
  if (mode == kMasked) {
    return static_cast<std::uint16_t>(fine() ? get_line(x_, y_, 4, 2) : get_line(x_, y_, 2, 4));
  }
  return 0;
}

void Video::update(std::uint16_t data) {
  const int x = x_;
  const int y = y_;
  switch (update_mode_ & 7) {
  case kText40:
    put_line(x, y, data, fine() ? 16 : 8, 1);
    break;
  case kText80:
    if (fine()) {
      put_line(x, y, data, 8, 1);
    } else {
      put_line(x, y, data, 4, 2);
    }
    break;
  case kCoarsePixel:
    if (fine()) {
      put_line(x, y, data, 8, 1);
    } else {
      put_coarse(x, y, pens_ & 0x0F);
    }
    break;
  case kMasked: { // the upper byte says which bits of the lower one are used
    const unsigned mask = data >> 8;
    const int pixels = fine() ? 4 : 2;
    const int bits = fine() ? 2 : 4;
    const unsigned old = get_line(x, y, pixels, bits);
    put_line(x, y, (mask & data) | (~mask & old & 0xFF), pixels, bits);
    break;
  }
  case kMoveRow:
    for (int i = 0; i < 16; ++i) {
      at(x * 16 + i, scroll_) = at(x * 16 + i, y);
    }
    break;
  case kDirect:
    if (fine()) {
      put_line(x, y, data, 8, 2);
    } else {
      put_line(x, y, data, 4, 4);
    }
    break;
  default: // kFinePixel, kFinePixel2
    put(x, y, (x & 1) != 0 ? pens_ : pens_ >> 2);
    break;
  }
}

// ---- the ports ----

std::uint16_t Video::status(std::int64_t clock) const {
  const int line = static_cast<int>(clock / kLineClocks % kLines);
  const int place = static_cast<int>(clock % kLineClocks);
  const int rows = (mode_ & kLow) != 0 ? kLowRows : kTallRows;
  const int top = (kHeight - rows) / 2;
  int value = 0;
  value |= place >= kBlankFrom && place < kBlankTo ? 0x01 : 0;
  value |= place < kDisplayClocks ? 0x02 : 0;
  value |= line >= kHeight ? 0x04 : 0;
  value |= line >= top && line < top + rows ? 0x08 : 0;
  return static_cast<std::uint16_t>(value);
}

std::uint16_t Video::read(int port, std::int64_t clock) {
  if (port < kScroll) {
    switch (port & 0x0E) {
    case 0x00:
      return read_pixels();
    case 0x04:
      ++y_;
      return read_pixels();
    case 0x0A:
      ++x_;
      return read_pixels();
    default:
      return 0;
    }
  }
  switch (port) {
  case kScroll:
    return scroll_;
  case kUpdateMode:
    return update_mode_;
  case kPens:
    return pens_;
  case kMode:
    return mode_;
  case kStatus:
    return status(clock);
  case kXCount:
    return x_;
  case kYCount:
    return y_;
  default:
    return 0;
  }
}

void Video::write(int port, std::uint16_t value) {
  if (port < kScroll) {
    bool loads = true;
    switch (port & 0x0E) {
    case 0x02:
      x_ = value;
      break;
    case 0x04:
      ++y_;
      loads = false;
      break;
    case 0x06:
      x_ = value;
      ++y_;
      break;
    case 0x0A:
      ++x_;
      loads = false;
      break;
    case 0x0C:
      y_ = value;
      break;
    case 0x0E:
      y_ = value;
      ++x_;
      break;
    default:
      loads = false;
      break;
    }
    if (port >= kFirstUpdate) {
      // A word that went into a counter isn't there for the pixels, which are then all of the first pen.
      constexpr unsigned kEveryPixel = 0x1111;
      update(loads ? static_cast<std::uint16_t>((pens_ & 0x0FU) * kEveryPixel) : value);
    }
    return;
  }
  switch (port) {
  case kScroll:
    scroll_ = static_cast<std::uint8_t>(value);
    break;
  case kUpdateMode:
    update_mode_ = static_cast<std::uint8_t>(value & 0x0F);
    break;
  case kPens:
    pens_ = static_cast<std::uint8_t>(value);
    break;
  case kMode:
    mode_ = static_cast<std::uint8_t>(value);
    break;
  default:
    if (port >= kStatus && port <= kLastColours) {
      const int bank = (port - kStatus) / 2;
      palette_[static_cast<std::size_t>(bank)] = value;
      for (int i = 0; i < 4; ++i) {
        const int colour = value >> (i * 4); // I, G, R, B
        const int bright = colour >> 3 & 1;
        const std::uint32_t red = level((colour & 2) | bright);
        const std::uint32_t green = level((colour >> 1 & 2) | bright);
        const std::uint32_t blue = level((colour << 1 & 2) | bright);
        colours_[static_cast<std::size_t>(bank * 4 + i)] = 0xFF000000 | red << 16 | green << 8 | blue;
      }
    }
    break;
  }
}

// ---- the picture ----

void Video::run_to(std::int64_t clock) {
  while (next_line_ <= clock) {
    const int line = static_cast<int>(next_line_ / kLineClocks % kLines);
    if (line < kHeight) {
      draw_line(line);
    }
    next_line_ += kLineClocks;
  }
}

void Video::draw_line(int line) {
  std::uint32_t* out = &picture_[static_cast<std::size_t>(line) * kWidth];
  const int rows = (mode_ & kLow) != 0 ? kLowRows : kTallRows;
  const int columns = (mode_ & kWide) != 0 ? 800 : 640;
  const int row = line - (kHeight - rows) / 2;
  const std::uint32_t border = colours_[mode_ & 0x0F];
  if (row < 0 || row >= rows) {
    std::fill_n(out, kWidth, border);
    return;
  }
  const int left = (kWidth - columns) / 2;
  std::fill_n(out, left, border);
  std::fill_n(out + left + columns, kWidth - left - columns, border);
  const std::uint8_t* pixels = &memory_[static_cast<std::size_t>(row) * kStride];
  out += left;
  if (fine()) {
    for (int x = 0; x < columns; ++x) {
      out[x] = colours_[static_cast<std::size_t>(pixels[x] << 2)];
    }
  } else {
    for (int x = 0; x < columns; x += 2) {
      const std::uint32_t colour = colours_[static_cast<std::size_t>(pixels[x] << 2 | pixels[x + 1])];
      out[x] = colour;
      out[x + 1] = colour;
    }
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("scroll", scroll_);
    archive.sync("update_mode", update_mode_);
    archive.sync("pens", pens_);
    archive.sync("mode", mode_);
    archive.sync("next_line", next_line_);
    if (archive.is_reading()) {
      const auto palette = palette_;
      for (std::size_t bank = 0; bank < palette.size(); ++bank) {
        write(kStatus + static_cast<int>(bank) * 2, palette[bank]);
      }
    }
  });
}

} // namespace vitrine::cores::nimbus

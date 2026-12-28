// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Juergen Buchmueller, Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/sharp/mz700_m.cpp (display mode and palette registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz/gdg.h"

namespace vitrine::cores::mz {
namespace {
enum Register { kWriteFormat = 0xcc, kReadFormat, kDisplayMode, kScroll, kPalette = 0xf0 };
enum Scroll { kOffsetLow, kOffsetHigh, kWidth, kStart, kEnd, kBorder, kClock };
enum Operation { kSingle, kXor, kOr, kReset, kReplace = 4, kPaint = 6 };
constexpr int kSecondFrame = 0x10;
constexpr int kAllPlanes = 2;

// The GDG adds intensity to the MZ's green, red, blue bits.
constexpr std::uint32_t kColours[] = {0xff000000, 0xff0000aa, 0xffaa0000, 0xffaa00aa, 0xff00aa00, 0xff00aaaa,
                                      0xffaaaa00, 0xffaaaaaa, 0xff555555, 0xff5555ff, 0xffff5555, 0xffff55ff,
                                      0xff55ff55, 0xff55ffff, 0xffffff55, 0xffffffff};
} // namespace

void Gdg::reset(bool power) {
  if (power) {
    memory_.fill(0);
  }
  mode_ = 8;
  write_format_ = read_format_ = 1;
  bank_ = 0;
  palette_ = {0, 1, 2, 3};
  scroll_.fill(0);
}

void Gdg::output(int port, std::uint8_t value) {
  switch (port & 0xff) {
  case kWriteFormat:
    write_format_ = value;
    break;
  case kReadFormat:
    read_format_ = value;
    break;
  case kDisplayMode:
    mode_ = value & 15;
    break;
  case kScroll:
    // OUT (C),A addresses the scroll registers with B (9Z-504M at E8EB).
    if ((port >> 8) <= kClock) {
      scroll_[port >> 8] = value;
    }
    break;
  case kPalette:
    if ((value & 0x40) != 0) {
      bank_ = value & 3;
    } else {
      palette_[(value >> 4) & 3] = value & 15;
    }
    break;
  }
}

int Gdg::planes(int format) const {
  // In 640-dot modes the even and odd pages of a colour form a single 16 KiB plane.
  const int available = wide() ? 5 : 15;
  if ((mode_ & kAllPlanes) != 0) {
    return available;
  }
  return available & ((format & kSecondFrame) != 0 ? 12 : 3);
}

int Gdg::address(int plane, int offset) const { return plane * 0x2000 + offset; }

std::uint8_t Gdg::read(int offset) const {
  const int active = planes(read_format_);
  const bool search = (read_format_ & 0x80) != 0;
  int result = 0xff;
  for (int plane = 0; plane < 4; ++plane) {
    const int bit = 1 << plane;
    if ((active & bit) != 0) {
      const int data = memory_[address(plane, offset)];
      if ((read_format_ & bit) != 0) {
        result &= data;
      } else if (search) {
        result &= ~data; // a match needs the zero planes too
      }
    }
  }
  return static_cast<std::uint8_t>(result);
}

void Gdg::write(int offset, std::uint8_t value) {
  const int operation = write_format_ >> 5;
  const int active = planes(write_format_);
  for (int plane = 0; plane < 4; ++plane) {
    const int bit = 1 << plane;
    const bool selected = (write_format_ & bit) != 0;
    if ((active & bit) == 0 || (!selected && operation < kReplace)) {
      continue;
    }
    auto& data = memory_[address(plane, offset)];
    switch (operation) {
    case kSingle:
      data = value;
      break;
    case kXor:
      data ^= value;
      break;
    case kOr:
      data |= value;
      break;
    case kReset:
      data &= static_cast<std::uint8_t>(~value);
      break;
    default:
      // Highway clears with WF=80 and draws with 83. BASIC uses C0 for masked pixels.
      data = static_cast<std::uint8_t>((selected ? value : 0) | (operation >= kPaint ? data & ~value : 0));
      break;
    }
  }
}

std::uint32_t Gdg::border() const { return kColours[scroll_[kBorder] & 15]; }

std::uint32_t Gdg::pixel(int x, int y) const {
  const int dot = wide() ? x : x / 2;
  int offset = y * (wide() ? 80 : 40) + dot / 8;
  const int start = scroll_[kStart] * 64;
  const int end = scroll_[kEnd] * 64;
  if (offset >= start && offset < end) {
    const int shift = (scroll_[kOffsetLow] | ((scroll_[kOffsetHigh] & 3) << 8)) * 8;
    offset = start + (offset - start + shift) % (end - start);
  }
  const int active = planes((mode_ & 1) * kSecondFrame);
  int colour = 0;
  int weight = 1;
  for (int plane = 0; plane < 4; ++plane) {
    if ((active & (1 << plane)) != 0) {
      if ((memory_[address(plane, offset)] & (1 << (dot & 7))) != 0) {
        colour |= weight;
      }
      weight *= 2;
    }
  }
  if (weight <= 4 || (colour >> 2) == bank_) {
    colour = palette_[colour & 3];
  }
  return kColours[colour];
}

void Gdg::sync_state(emu::StateArchive& archive) {
  archive.section("gdg", 1, [&] {
    archive.sync_array("planes", std::span(memory_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync_array("scroll", std::span(scroll_));
    archive.sync("display", mode_);
    archive.sync("read", read_format_);
    archive.sync("write", write_format_);
    archive.sync("bank", bank_);
  });
}
} // namespace vitrine::cores::mz

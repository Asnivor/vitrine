// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/tt_video.h"

#include "cores/atari030/clocks.h"

#include <algorithm>

namespace vitrine::cores::atari030 {
namespace {
constexpr std::uint32_t kBlack = 0xff000000;
constexpr std::uint32_t kWhite = 0xffffffff;
constexpr int kBorderX = 32;
constexpr int kBorderY = 16;
constexpr int kModeColumns = 640;
constexpr int kGrey = 0x1000;   // FF8262: a grey of eight bits in place of the colours
constexpr int kHold = 0x8000;   // FF8262: colour 0 repeats the pixel before it
constexpr int kDuochrome = 254; // ST high's two entries

// The two palettes: the ST's nibbles have their lowest bit at the top (as the STE's), the TT's are in order.
// (Hatari video.c, Video_TTColor*_Write)
int from_st(int value) { return ((value & 0x777) << 1) | ((value & 0x888) >> 3); }
int to_st(int value) { return ((value & 0xeee) >> 1) | ((value & 0x111) << 3); }
} // namespace

TtVideo::TtVideo() : screen_(static_cast<std::size_t>(kHighWidth) * kHighHeight, kBlack) {}

void TtVideo::reset(std::int64_t now) {
  palette_.fill(0);
  shift_ = 0;
  base_ = 0;
  address_ = 0;
  sync_ = 0;
  scroll_.fill(0);
  phase_ = Phase::Start;
  line_ = 0;
  display_ = false;
  line_start_ = now;
  blank();
  schedule();
}

void TtVideo::blank() { std::ranges::fill(screen_, kBlack); }

// A line of the VGA modes is 1016 clocks of the 32 MHz crystal, 31.6 kHz, and a field 526 lines, 60 Hz; TT high's are
// 448 and 1002, 71.6 kHz and 71.5 Hz (Hatari video.c, the TT's lines and cycles, and the TTM195's specification).
TtVideo::Timing TtVideo::timing() const {
  switch (mode()) {
  case kStLow:
  case kStMedium:
    return {1016, 526, 188, 640, 76, 400, 160, true};
  case kStHigh:
    return {1016, 526, 188, 640, 76, 400, 80, false};
  case kTtHigh:
    return {448, 1002, 100, 320, 38, 960, 160, false};
  default:
    return {1016, 526, 188, 640, 36, 480, 320, false};
  }
}

std::int64_t TtVideo::line_rate() const { return 100 * kMasterClock / timing().line; }
std::int64_t TtVideo::field_rate() const { return line_rate() / timing().lines; }

std::uint32_t TtVideo::colour(int index) const {
  const int value = palette_[static_cast<std::size_t>(index)];
  if ((shift_ & kGrey) != 0) {
    return kBlack | static_cast<std::uint32_t>(value & 0xff) * 0x010101u;
  }
  const auto gun = [value](int shift) { return static_cast<std::uint32_t>((value >> shift & 15) * 17); };
  return kBlack | gun(8) << 16 | gun(4) << 8 | gun(0);
}

void TtVideo::draw_line(std::span<const std::uint8_t> ram, const Timing& now, int row) {
  const bool is_high = high();
  const int pitch = is_high ? kHighWidth : kWidth;
  const int top = is_high ? (kHighHeight - now.display_lines) / 2 : (kHeight - now.display_lines) / 2;
  auto* out = screen_.data() + static_cast<std::ptrdiff_t>(top + row) * pitch + kBorderX;
  const auto word = [&](std::uint32_t address) {
    return address + 1 < ram.size() ? ram[address] << 8 | ram[address + 1] : 0;
  };
  int planes = 1;
  int bank = 0;
  std::array<std::uint32_t, 256> colours{};
  switch (mode()) {
  case kTtLow:
    planes = 8;
    break;
  case kStLow:
  case kTtMedium:
    planes = 4;
    bank = (shift_ & 15) * 16;
    break;
  case kStMedium:
    planes = 2;
    bank = (shift_ & 15) * 16;
    break;
  default:
    break;
  }
  if (is_high) {
    colours[0] = kWhite;
    colours[1] = kBlack;
  } else if (planes == 1) {
    // bit 1 of the first colour turns ST high's two entries round (Hatari video.c)
    const int swapped = palette_[0] >> 1 & 1;
    colours[static_cast<std::size_t>(swapped)] = colour(kDuochrome);
    colours[static_cast<std::size_t>(swapped ^ 1)] = colour(kDuochrome + 1);
  } else {
    for (int i = 0; i < 1 << planes; ++i) {
      colours[static_cast<std::size_t>(i)] = colour(bank + i);
    }
  }
  const bool wide = mode() == kTtLow || mode() == kStLow; // 320 pixels
  const bool hold = (shift_ & kHold) != 0;
  std::uint32_t previous = kBlack;
  std::uint32_t address = address_;
  const int groups = now.bytes / (planes * 2);
  for (int group = 0; group < groups; ++group) {
    std::array<int, 8> words{};
    for (int plane = 0; plane < planes; ++plane) {
      words[static_cast<std::size_t>(plane)] = word(address);
      address += 2;
    }
    for (int bit = 15; bit >= 0; --bit) {
      int index = 0;
      for (int plane = 0; plane < planes; ++plane) {
        index |= (words[static_cast<std::size_t>(plane)] >> bit & 1) << plane;
      }
      if (!hold || index != 0) {
        previous = colours[static_cast<std::size_t>(index)];
      }
      *out++ = previous;
      if (wide) {
        *out++ = previous;
      }
    }
  }
}

void TtVideo::schedule() {
  const auto now = timing();
  switch (phase_) {
  case Phase::Start:
    next_ = line_start_ + now.display_start;
    break;
  case Phase::Display:
    next_ = line_start_ + now.display_start + now.display_length;
    break;
  case Phase::End:
    next_ = line_start_ + now.line;
    break;
  }
}

BeamEvents TtVideo::step(std::span<const std::uint8_t> ram) {
  BeamEvents events;
  const auto now = timing();
  const int row = line_ - now.first_line;
  const bool shown = row >= 0 && row < now.display_lines;
  switch (phase_) {
  case Phase::Start:
    // the lines shown twice are one line of the memory, and one pulse for the timers
    if (shown && !display_) {
      display_ = true;
      events.display = true;
    }
    phase_ = Phase::Display;
    break;
  case Phase::Display:
    if (shown) {
      draw_line(ram, now, row);
      if (!now.doubled || (row & 1) != 0) {
        address_ += static_cast<std::uint32_t>(now.bytes);
      }
    }
    if (display_ && (!shown || !now.doubled || (row & 1) != 0)) {
      display_ = false;
      events.display = true;
    }
    phase_ = Phase::End;
    break;
  case Phase::End:
    line_start_ += now.line;
    events.line = true;
    if (++line_ >= now.lines) {
      line_ = 0;
      address_ = base_;
      events.field = true;
    }
    phase_ = Phase::Start;
    break;
  }
  schedule();
  return events;
}

void TtVideo::set_shift(int value) {
  const int before = mode();
  shift_ = static_cast<std::uint16_t>(value);
  if (mode() != before) {
    blank();
    schedule();
  }
}

std::uint8_t TtVideo::read(int offset, std::int64_t now) const {
  switch (offset) {
  case 0x01:
    return static_cast<std::uint8_t>(base_ >> 16);
  case 0x03:
    return static_cast<std::uint8_t>(base_ >> 8);
  case 0x0d:
    return static_cast<std::uint8_t>(base_);
  case 0x05:
  case 0x07:
  case 0x09: {
    auto address = address_;
    if (phase_ == Phase::Display && display_) {
      const auto shape = timing();
      const auto gone = std::clamp<std::int64_t>(now - line_start_ - shape.display_start, 0, shape.display_length);
      address += static_cast<std::uint32_t>(gone * shape.bytes / shape.display_length) & ~7u;
    }
    return static_cast<std::uint8_t>(address >> (9 - offset) * 4);
  }
  case 0x0a:
    return sync_;
  case 0x60: // the ST's own mode register
    return static_cast<std::uint8_t>(mode() <= kStHigh ? mode() : 0);
  case 0x62:
    return static_cast<std::uint8_t>(shift_ >> 8);
  case 0x63:
    return static_cast<std::uint8_t>(shift_);
  case 0x64:
  case 0x65:
    return scroll_[static_cast<std::size_t>(offset - 0x64)];
  default:
    break;
  }
  if (offset >= 0x40 && offset < 0x60) {
    const int value = to_st(palette_[static_cast<std::size_t>(st_entry(offset))]);
    return static_cast<std::uint8_t>((offset & 1) != 0 ? value : value >> 8);
  }
  return 0;
}

void TtVideo::write(int offset, std::uint8_t value) {
  const auto put = [value](std::uint32_t& address, int shift) {
    address = (address & ~(0xffu << shift)) | static_cast<std::uint32_t>(value) << shift;
  };
  switch (offset) {
  case 0x01:
    put(base_, 16);
    base_ &= ~0xffu; // as on the STE
    break;
  case 0x03:
    put(base_, 8);
    base_ &= ~0xffu;
    break;
  case 0x0d:
    put(base_, 0);
    base_ &= ~7u;
    break;
  case 0x05:
  case 0x07:
  case 0x09:
    put(address_, (9 - offset) * 4);
    break;
  case 0x0a:
    sync_ = value;
    break;
  case 0x60:
    if ((value & 3) != 3) {
      set_shift((shift_ & 0xf8ff) | (value & 3) << 8);
    }
    break;
  case 0x62:
    set_shift((shift_ & 0x00ff) | (value & 0x97) << 8);
    break;
  case 0x63:
    shift_ = static_cast<std::uint16_t>((shift_ & 0xff00) | (value & 0x0f));
    break;
  case 0x64:
  case 0x65:
    scroll_[static_cast<std::size_t>(offset - 0x64)] = value;
    break;
  default:
    if (offset >= 0x40 && offset < 0x60) {
      auto& entry = palette_[static_cast<std::size_t>(st_entry(offset))];
      const int before = to_st(entry);
      const int after = (offset & 1) != 0 ? (before & 0xf00) | value : (before & 0x0ff) | (value & 15) << 8;
      entry = static_cast<std::uint16_t>(from_st(after));
    }
    break;
  }
}

std::uint8_t TtVideo::read_palette(int offset) const {
  const int value = palette_[static_cast<std::size_t>(offset / 2)];
  return static_cast<std::uint8_t>((offset & 1) != 0 ? value : value >> 8);
}

void TtVideo::write_palette(int offset, std::uint8_t value) {
  auto& entry = palette_[static_cast<std::size_t>(offset / 2)];
  entry = static_cast<std::uint16_t>((offset & 1) != 0 ? (entry & 0xf00) | value : (entry & 0x0ff) | (value & 15) << 8);
}

void TtVideo::sync_state(emu::StateArchive& archive) {
  // Each field draws its whole picture again, so that isn't kept: only what a mode's change would leave behind matters.
  const int before = mode();
  archive.section("TT video", 1, [&] {
    archive.sync_array("Palette", std::span(palette_));
    archive.sync("Shift", shift_);
    archive.sync("Base", base_);
    archive.sync("Address", address_);
    archive.sync("Sync", sync_);
    archive.sync_array("Scroll", std::span(scroll_));
    archive.sync("Phase", phase_);
    archive.sync("Line", line_);
    archive.sync("Display", display_);
    archive.sync("LineStart", line_start_);
    archive.sync("Next", next_);
  });
  if (archive.is_reading() && mode() != before) {
    blank();
  }
}

} // namespace vitrine::cores::atari030

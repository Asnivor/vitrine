// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Miodrag Milanovic, Karl-Ludwig Deisenhofer
// Derived from: MAME @ db241df3f0
//               src/mame/dec/vtvideo.cpp (the attributes' brightness, the row of the underline and the stretched
// dot) Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/rainbow/video.h"

#include <algorithm>

namespace vitrine::cores::rainbow {
namespace {

// Of a row.
constexpr int kScrolls = 0x01;
constexpr int kSizes = 0x06;
constexpr int kBottomHalf = 0x00;
constexpr int kTopHalf = 0x04;
constexpr int kNormal = 0x06;
// Of a character.
constexpr int kReverse = 0x01;
constexpr int kNotBold = 0x02;
constexpr int kNotBlinking = 0x04;
constexpr int kNotUnderlined = 0x08;

constexpr std::uint8_t kEndOfRow = 0xFF;
constexpr int kUnderlineScan = 8;

} // namespace

Video::Video(std::span<const std::uint8_t> characters)
    : characters_(characters), memory_(kMemoryBytes), picture_(static_cast<std::size_t>(kWidth) * kFieldRows * 2) {
  set_colour(255, 255, 255);
}

void Video::reset() {
  wide_ = false;
  fifty_hertz_ = false;
  interlaced_ = true;
  dense_ = false;
  shown_ = false;
  reversed_ = false;
  blink_ = false;
  latch_low_ = 0;
  latch_ = 0;
  interrupt_ = false;
}

// Four brightnesses: off, dim, normal and bold.
void Video::set_colour(int red, int green, int blue) {
  constexpr std::array<int, 4> kPercent = {0, 60, 80, 100};
  for (std::size_t level = 0; level < colours_.size(); ++level) {
    const auto part = [&](int full) { return static_cast<std::uint32_t>(full * kPercent[level] / 100); };
    colours_[level] = 0xFF000000U | part(red) << 16 | part(green) << 8 | part(blue);
  }
}

// ---- its two chips ----

void Video::write_timing(std::uint8_t value) {
  constexpr int kRate = 0x20;
  constexpr int kChoice = 0x10;
  const bool choice = (value & kChoice) != 0;
  if ((value & kRate) != 0) {
    fifty_hertz_ = choice;
    interlaced_ = false;
  } else {
    wide_ = choice;
    interlaced_ = true;
  }
}

void Video::write_control(std::uint8_t value) {
  switch (value & 0x0F) {
  case 0x0:
  case 0x1:
  case 0x2:
  case 0x3:
    latch_low_ = value & 3;
    break;
  case 0x4:
  case 0x5:
  case 0x6:
  case 0x7:
    latch_ = (value & 3) << 2 | latch_low_;
    break;
  case 0x8:
    blink_ = !blink_;
    break;
  case 0x9:
    interrupt_ = false;
    break;
  case 0xA:
    reversed_ = true;
    break;
  case 0xB:
    reversed_ = false;
    break;
  case 0xD:
  case 0xF:
    dense_ = (value & 2) != 0;
    blink_ = false;
    break;
  default:
    break;
  }
}

// ---- its beam ----

void Video::run_to(std::int64_t clock) {
  while (clock >= line_start_ + kLineClocks) {
    draw_line();
    line_start_ += kLineClocks;
    fetching_ = false;
    if (++line_ == blank_lines() + kFieldRows) {
      interrupt_ = true;
    }
    if (line_ >= lines_) {
      start_field();
    }
    // What the next line needs is fetched as it starts.
    const bool in_rows = line_ < blank_lines() + kFieldRows;
    if (in_rows && !started_) {
      started_ = true;
      count_ = forty_eight() && odd_field_ ? 1 : 0;
      fetch(0, kNormal);
      fetching_ = true;
    }
  }
}

void Video::start_field() {
  line_ = 0;
  field_done_ = true;
  started_ = false;
  scroll_ = latch_;
  odd_field_ = interlaced_ && !odd_field_;
  const int shortest = fifty_hertz_ ? 312 : 262;
  lines_ = shortest + (odd_field_ ? 1 : 0);
}

bool Video::take_field() {
  const bool done = field_done_;
  field_done_ = false;
  return done;
}

void Video::fetch(std::uint16_t address, std::uint8_t line) {
  constexpr std::uint16_t kMask = 0x0FFF;
  row_.line = line;
  row_.length = 0;
  std::uint16_t at = address & kMask;
  const auto character = [&](std::uint16_t place) { return memory_[place & kMask]; };
  while (row_.length < columns() && character(at) != kEndOfRow) {
    const auto place = static_cast<std::size_t>(row_.length++);
    row_.characters[place] = character(at);
    row_.attributes[place] = memory_[kAttributes + at];
    at = static_cast<std::uint16_t>((at + 1) & kMask);
  }
  const auto low = static_cast<std::uint16_t>((at + 1) & kMask);
  row_.next = static_cast<std::uint16_t>(character(static_cast<std::uint16_t>(low + 1)) << 8 | character(low));
  row_.next_line = memory_[kAttributes + low];
}

void Video::draw_line() {
  const int shown = line_ - blank_lines();
  if (!started_ || shown >= kFieldRows) {
    return;
  }
  const int last = kRowScans - 1;
  const bool scrolls = (row_.line & kScrolls) != 0;
  const int scan = (count_ + (scrolls ? scroll_ : 0)) % kRowScans;
  if (shown >= 0) {
    const int at = forty_eight() ? shown * 2 + (odd_field_ ? 1 : 0) : shown;
    draw_row(&picture_[static_cast<std::size_t>(at) * kWidth], scan);
  }
  // A region that has moved ends its rows elsewhere than the rest, but its last one gives way to the row below it.
  const int step = forty_eight() ? 2 : 1;
  const bool next_scrolls = (row_.next_line & kScrolls) != 0;
  const bool ends = scrolls && next_scrolls ? scan + step > last : count_ + step > last;
  count_ = (count_ + step) % kRowScans;
  if (ends) {
    fetch(row_.next, row_.next_line);
    fetching_ = true;
  }
}

void Video::draw_row(std::uint32_t* out, int scan) const {
  const int width = columns() * cell();
  if (!shown_) {
    std::fill_n(out, width, colours_[0]);
    return;
  }
  const int size = row_.line & kSizes;
  const int dot = size == kNormal ? 1 : 2;
  if (size == kTopHalf) {
    scan /= 2;
  } else if (size == kBottomHalf) {
    scan = scan / 2 + kRowScans / 2;
  }
  constexpr int kEmptyScan = 0x0F;
  const int row = scan == 0 ? kEmptyScan : scan - 1;
  const std::uint32_t* const end = out + width;
  bool before = false; // the dot to the left: each lasts for one more
  for (int place = 0; place < row_.length && out < end; ++place) {
    const auto at = static_cast<std::size_t>(place);
    const int attributes = row_.attributes[at];
    int bits = characters_[static_cast<std::size_t>(row_.characters[at] << 4 | row)];
    if ((attributes & kNotUnderlined) == 0 && scan == kUnderlineScan) {
      bits = 0xFF;
    }
    const bool dimmed = (attributes & kNotBlinking) == 0 && blink_;
    const int bold = (attributes & kNotBold) == 0 ? 1 : 0;
    const bool reverse = ((attributes & kReverse) != 0) != reversed_;
    const std::uint32_t ink = colours_[static_cast<std::size_t>(reverse ? 0 : 2 + bold - (dimmed ? 1 : 0))];
    const std::uint32_t paper = colours_[static_cast<std::size_t>(reverse ? 1 + bold - (dimmed ? 1 : 0) : 0)];
    for (int column = 0; column < cell(); ++column) {
      const bool lit = (bits >> std::max(7 - column, 0) & 1) != 0;
      for (int part = 0; part < dot && out < end; ++part) {
        *out++ = lit || before ? ink : paper;
        before = lit;
      }
    }
  }
  std::fill(out, out + (end - out), colours_[reversed_ ? 1 : 0]);
}

emu::VideoView Video::view() const {
  constexpr int kVirtualWidth = 640;
  constexpr int kVirtualHeight = 480;
  return {picture_.data(), columns() * cell(), forty_eight() ? kFieldRows * 2 : kFieldRows,
          kWidth,          kVirtualWidth,      kVirtualHeight};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("wide", wide_);
    archive.sync("fifty_hertz", fifty_hertz_);
    archive.sync("interlaced", interlaced_);
    archive.sync("dense", dense_);
    archive.sync("shown", shown_);
    archive.sync("reversed", reversed_);
    archive.sync("blink", blink_);
    archive.sync("latch_low", latch_low_);
    archive.sync("latch", latch_);
    archive.sync("scroll", scroll_);
    archive.sync("line_start", line_start_);
    archive.sync("line", line_);
    archive.sync("lines", lines_);
    archive.sync("odd_field", odd_field_);
    archive.sync("field_done", field_done_);
    archive.sync("interrupt", interrupt_);
    archive.sync("fetching", fetching_);
    archive.sync_array("row_characters", std::span(row_.characters));
    archive.sync_array("row_attributes", std::span(row_.attributes));
    archive.sync("row_length", row_.length);
    archive.sync("row_next", row_.next);
    archive.sync("row_line", row_.line);
    archive.sync("row_next_line", row_.next_line);
    archive.sync("count", count_);
    archive.sync("started", started_);
  });
}

} // namespace vitrine::cores::rainbow

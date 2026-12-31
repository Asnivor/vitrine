// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2001-2016 Ian Collier, Russell Marks, Philip Kendall
// Copyright (C) 2026 Vitrine contributors
// Derived from: Fuse @ be08653c4b
//               printer.c (the ZX Printer: printer_zxp_read and printer_zxp_write, after Ian Collier's xz80),
// GPL-2.0-or-later

#include "devices/printer/zx_printer/zx_printer.h"

#include <algorithm>

namespace vitrine::devices {

namespace {
constexpr int kDotTimes = 384;    // a line's dot times, stylus to stylus
constexpr int kLeadIn = 64;       // before the paper
constexpr int kBlankFrames = 400; // Fuse's limit on the paper run out at one write
} // namespace

ZxPrinter::ZxPrinter(std::int64_t frame_length, int slow_dot_cycles)
    : frame_length_(frame_length), slow_dot_cycles_(slow_dot_cycles) {
  printed_.reserve(kRowsRoom * kRowBytes);
  printed_text_.reserve(kRowsRoom / 8 * kTextRoom);
}

// The dot time reached (-64 at the start of the line), with the time since it began limited as Fuse limits it.
int ZxPrinter::dot_reached(std::int64_t now, int cycles_per_dot) const {
  const std::int64_t cycles = std::clamp<std::int64_t>(now - start_, 0, kBlankFrames * frame_length_);
  return static_cast<int>(cycles / cycles_per_dot) - kLeadIn;
}

std::uint8_t ZxPrinter::read(std::int64_t now) const {
  if (speed_ == 0) {
    return 0x3E;
  }
  int cpp = slow_dot_cycles_ / speed_;
  int x = dot_reached(now, cpp);
  int pix = pixel_;
  int sp = new_speed_;
  while (x > kWidth + kLeadIn) { // on a later line: where on it
    pix = -1;
    x -= kDotTimes;
    if (sp != 0) {
      x = (x + kLeadIn) * cpp;
      cpp = slow_dot_cycles_ / sp;
      x = x / cpp - kLeadIn;
      sp = 0;
    }
  }
  std::uint8_t ans = (x > -10 && x < 0) || stylus_ ? 0xBE : 0x3E;
  if (x > pix) {
    ans |= 0x01;
  }
  return ans;
}

void ZxPrinter::write(std::uint8_t b, std::int64_t now) {
  if (speed_ == 0) {
    if ((b & 0x04) == 0) {
      speed_ = (b & 0x02) != 0 ? 1 : 2;
      start_ = now;
      stylus_ = (b & 0x80) != 0;
      on_since_ = now;
      pixel_ = -1;
      burnt_ = -1;
    }
    return;
  }
  int cpp = slow_dot_cycles_ / speed_;
  int x = dot_reached(now, cpp);
  fill(pixel_, x);
  if (x >= kWidth && pixel_ < kWidth) {
    output_line();
  }
  while (x >= kWidth + kLeadIn) { // on to the next line
    start_ += static_cast<std::int64_t>(cpp) * kDotTimes;
    x -= kDotTimes;
    if (new_speed_ != 0) {
      speed_ = new_speed_;
      new_speed_ = 0;
      x = (x + kLeadIn) * cpp;
      cpp = slow_dot_cycles_ / speed_;
      x = x / cpp - kLeadIn;
    }
    burnt_ = -1;
    fill(0, x);
    if (x >= kWidth) {
      output_line();
    }
  }
  if (x < 0) {
    x = -1;
  }
  // the dot the stylus is over now: burnt if it has been on long enough in it
  if (x >= 0 && x < kWidth && stylus_ &&
      now - std::max(on_since_, start_ + static_cast<std::int64_t>(x + kLeadIn) * cpp) >= kBurnCycles) {
    burnt_ = x;
  }
  if ((b & 0x04) != 0) { // stopped: the rest of the line as the stylus left it
    if (x >= 0 && x < kWidth) {
      fill(x, kWidth);
      output_line();
    }
    speed_ = 0;
    stylus_ = false;
    burnt_ = -1;
    text_row_ = 0; // the next line of text starts with the motor
    return;
  }
  pixel_ = x;
  if ((b & 0x80) != 0 && !stylus_) {
    on_since_ = now;
  }
  stylus_ = (b & 0x80) != 0;
  if (x < 0) {
    speed_ = (b & 0x02) != 0 ? 1 : 2;
  } else {
    new_speed_ = (b & 0x02) != 0 ? 1 : 2;
    if (new_speed_ == speed_) {
      new_speed_ = 0;
    }
  }
}

void ZxPrinter::fill(int from, int to) {
  for (int i = std::max(from, 0); i < to && i < kWidth; ++i) {
    line_[static_cast<std::size_t>(i)] = stylus_ || i == burnt_ ? 1 : 0;
  }
}

void ZxPrinter::output_line() {
  if (printed_.size() + kRowBytes > kRowsRoom * kRowBytes) {
    return;
  }
  for (std::size_t i = 0; i < kRowBytes; ++i) {
    std::uint8_t d = 0;
    for (std::size_t j = 0; j < 8; ++j) {
      d = static_cast<std::uint8_t>((d << 1) | (line_[i * 8 + j] != 0 ? 1 : 0));
    }
    printed_.push_back(d);
  }
  std::ranges::copy(std::span(printed_).last(kRowBytes), text_rows_[text_row_].begin());
  if (++text_row_ == text_rows_.size()) {
    text_row_ = 0;
    read_text();
  }
}

// The line of text in the last eight rows, by the characters the machine has; what matches none is a space.
void ZxPrinter::read_text() {
  constexpr unsigned kFirst = 32;
  constexpr unsigned kLast = 127;
  if (!character_address_ || !character_read_ || printed_text_.size() + kTextRoom > printed_text_.capacity()) {
    return;
  }
  const std::uint16_t base = character_address_();
  const auto line_start = printed_text_.size();
  auto line_end = line_start;
  for (std::size_t cell = 0; cell < kRowBytes; ++cell) {
    unsigned found = kFirst;
    for (unsigned code = kFirst; code <= kLast; ++code) {
      const auto differs = [&](unsigned row) {
        return text_rows_[row][cell] ^ character_read_(static_cast<std::uint16_t>(base + code * 8 + row));
      };
      const auto first = differs(0); // nothing, or every dot of an inverse character
      bool same = first == 0 || first == 0xFF;
      for (unsigned row = 1; row < text_rows_.size() && same; ++row) {
        same = differs(row) == first;
      }
      if (same) {
        found = code;
        break;
      }
    }
    if (found == 96) { // Sinclair's own
      for (const char letter : {'\xC2', '\xA3'}) {
        printed_text_.push_back(letter);
      }
    } else if (found == 127) {
      for (const char letter : {'\xC2', '\xA9'}) {
        printed_text_.push_back(letter);
      }
    } else {
      printed_text_.push_back(static_cast<char>(found));
    }
    line_end = found != kFirst ? printed_text_.size() : line_end;
  }
  printed_text_.resize(line_end);
  printed_text_.push_back('\n');
}

void ZxPrinter::sync_state(emu::StateArchive& ar) {
  ar.section("ZxPrinter", 1, [&] {
    ar.sync("speed", speed_);
    ar.sync("new_speed", new_speed_);
    ar.sync("start", start_);
    ar.sync("stylus", stylus_);
    ar.sync("pixel", pixel_);
    ar.sync("burnt", burnt_);
    ar.sync("on_since", on_since_);
    ar.sync_array("line", std::span(line_));
  });
}

} // namespace vitrine::devices

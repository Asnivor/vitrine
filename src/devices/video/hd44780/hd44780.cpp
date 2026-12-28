// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0
//               src/devices/video/hd44780.cpp (the address counter, the instructions and their times)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/hd44780/hd44780.h"

#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kSpace = 0x20;
constexpr std::uint8_t kAllDots = 0x1F;
constexpr std::uint8_t kBusy = 0x80;

// In cycles of the oscillator.
constexpr int kShortTime = 10;
constexpr int kLongTime = 410; // clear and home
constexpr int kBlinkTime = 102400;

constexpr int to_clock(int oscillator_cycles, int clock_hz, int oscillator_hz) {
  return static_cast<int>((static_cast<std::int64_t>(oscillator_cycles) * clock_hz + oscillator_hz - 1) /
                          oscillator_hz);
}

} // namespace

Hd44780::Hd44780(int clock_hz, int oscillator_hz)
    : clock_hz_(clock_hz), oscillator_hz_(oscillator_hz),
      blink_period_(to_clock(kBlinkTime, clock_hz, oscillator_hz)), font_(kFontSize, 0) {
  reset();
}

void Hd44780::set_font(std::vector<std::uint8_t> font) {
  if (font.size() != kFontSize) {
    throw std::runtime_error("HD44780: a character generator is 4096 bytes");
  }
  font_ = std::move(font);
}

void Hd44780::reset() {
  text_.fill(kSpace);
  user_.fill(0);
  address_ = 0;
  user_selected_ = false;
  display_on_ = false;
  cursor_on_ = false;
  blink_on_ = false;
  shift_on_ = false;
  step_ = 1;
  wide_bus_ = true;
  low_half_ = false;
  high_half_ = 0;
  lines_ = 1;
  character_height_ = 8;
  shift_ = 0;
  blink_time_ = 0;
  blink_phase_ = false;
  busy_for(kLongTime);
}

void Hd44780::advance(int cycles) {
  busy_ = busy_ > cycles ? busy_ - cycles : 0;
  blink_time_ += cycles;
  if (blink_time_ >= blink_period_) {
    blink_time_ -= blink_period_;
    blink_phase_ = !blink_phase_;
  }
}

void Hd44780::busy_for(int oscillator_cycles) { busy_ = to_clock(oscillator_cycles, clock_hz_, oscillator_hz_); }

std::uint8_t Hd44780::status() const { return static_cast<std::uint8_t>((busy_ > 0 ? kBusy : 0) | (address_ & 0x7F)); }

std::uint8_t Hd44780::memory() const {
  return user_selected_ ? user_[static_cast<std::size_t>(address_ & 0x3F)]
                        : text_[static_cast<std::size_t>(address_ & 0x7F)];
}

std::uint8_t Hd44780::read(bool data) {
  const std::uint8_t value = data ? memory() : status();
  if (!wide_bus_) {
    low_half_ = !low_half_;
    if (low_half_) {
      return static_cast<std::uint8_t>(value & 0xF0);
    }
  }
  if (data) {
    busy_for(kShortTime);
    move_address(step_);
  }
  return wide_bus_ ? value : static_cast<std::uint8_t>(value << 4);
}

// An instruction is taken whether or not the last is done, as programs that count the time themselves need.
void Hd44780::write(bool data, std::uint8_t value) {
  if (!wide_bus_) {
    low_half_ = !low_half_;
    if (low_half_) {
      high_half_ = static_cast<std::uint8_t>(value & 0xF0);
      return;
    }
    value = static_cast<std::uint8_t>(high_half_ | (value >> 4));
  }
  if (data) {
    write_data(value);
  } else {
    execute(value);
  }
}

void Hd44780::write_data(std::uint8_t value) {
  if (user_selected_) {
    user_[static_cast<std::size_t>(address_ & 0x3F)] = value;
  } else {
    text_[static_cast<std::size_t>(address_ & 0x7F)] = value;
  }
  busy_for(kShortTime);
  move_address(step_);
  if (shift_on_) {
    shift_display(step_);
  }
}

// The highest bit that is set says which instruction it is.
void Hd44780::execute(std::uint8_t instruction) {
  const auto bit = [instruction](int number) { return ((instruction >> number) & 1) != 0; };
  busy_for(kShortTime);
  if (bit(7)) {
    user_selected_ = false;
    address_ = instruction & 0x7F;
    wrap_address();
  } else if (bit(6)) {
    user_selected_ = true;
    address_ = instruction & 0x3F;
  } else if (bit(5)) {
    set_function(instruction);
  } else if (bit(4)) {
    const int step = bit(2) ? 1 : -1;
    if (bit(3)) {
      shift_display(step);
    } else {
      move_address(step);
    }
  } else if (bit(3)) {
    display_on_ = bit(2);
    cursor_on_ = bit(1);
    blink_on_ = bit(0);
  } else if (bit(2)) {
    step_ = bit(1) ? 1 : -1;
    shift_on_ = bit(0);
  } else if (bit(1)) {
    home();
  } else if (bit(0)) {
    text_.fill(kSpace);
    home();
  }
}

void Hd44780::set_function(std::uint8_t instruction) {
  constexpr std::uint8_t kWideBus = 0x10;
  constexpr std::uint8_t kTwoLines = 0x08;
  constexpr std::uint8_t kTall = 0x04;
  const bool two_lines = (instruction & kTwoLines) != 0;
  wide_bus_ = (instruction & kWideBus) != 0;
  low_half_ = false;
  lines_ = two_lines ? 2 : 1;
  character_height_ = !two_lines && (instruction & kTall) != 0 ? 10 : 8;
  wrap_address();
}

void Hd44780::home() {
  address_ = 0;
  user_selected_ = false;
  step_ = 1;
  shift_ = 0;
  busy_for(kLongTime);
}

void Hd44780::move_address(int step) {
  if (!user_selected_ && lines_ == 2 && step < 0 && address_ == kSecondLine) {
    address_ = kCharacters / 2 - 1;
    return;
  }
  address_ += step;
  wrap_address();
}

void Hd44780::wrap_address() {
  if (user_selected_) {
    address_ &= 0x3F;
    return;
  }
  const int last = lines_ == 1 ? kCharacters - 1 : kSecondLine + kCharacters / 2 - 1;
  if (address_ > last) {
    address_ -= last + 1;
  } else if (address_ < 0) {
    address_ = last;
  } else if (lines_ == 2 && address_ >= kCharacters / 2 && address_ < kSecondLine) {
    address_ += kSecondLine - kCharacters / 2;
  }
}

void Hd44780::shift_display(int step) { shift_ = (shift_ + step + kCharacters) % kCharacters; }

std::uint8_t Hd44780::character(int line, int position) const {
  if (line >= lines_) {
    return ' ';
  }
  return text_[static_cast<std::size_t>(line * kSecondLine + (position + shift_) % (kCharacters / lines_))];
}

std::uint8_t Hd44780::dots(int line, int position, int row) const {
  if (!display_on_ || line >= lines_ || row >= character_height_) {
    return 0;
  }
  const int at = line * kSecondLine + (position + shift_) % (kCharacters / lines_);
  if (at == address_ && !user_selected_) {
    if (blink_on_ && blink_phase_) {
      return kAllDots;
    }
    if (cursor_on_ && row == character_height_ - 1) {
      return kAllDots;
    }
  }
  constexpr int kUserCodes = 0x10; // the eight characters, twice
  const int code = text_[static_cast<std::size_t>(at)];
  if (code >= kUserCodes) {
    return static_cast<std::uint8_t>(font_[static_cast<std::size_t>(code * 16 + row)] & kAllDots);
  }
  const int offset = character_height_ == 8 ? (code & 7) * 8 + row : ((code >> 1) & 3) * 16 + row;
  return static_cast<std::uint8_t>(user_[static_cast<std::size_t>(offset)] & kAllDots);
}

void Hd44780::sync_state(emu::StateArchive& archive) {
  archive.section("hd44780", 1, [&] {
    archive.sync_array("text", std::span(text_));
    archive.sync_array("user", std::span(user_));
    archive.sync("address", address_);
    archive.sync("user_selected", user_selected_);
    archive.sync("display_on", display_on_);
    archive.sync("cursor_on", cursor_on_);
    archive.sync("blink_on", blink_on_);
    archive.sync("shift_on", shift_on_);
    archive.sync("step", step_);
    archive.sync("wide_bus", wide_bus_);
    archive.sync("low_half", low_half_);
    archive.sync("high_half", high_half_);
    archive.sync("lines", lines_);
    archive.sync("character_height", character_height_);
    archive.sync("shift", shift_);
    archive.sync("busy", busy_);
    archive.sync("blink_time", blink_time_);
    archive.sync("blink_phase", blink_phase_);
    if (archive.is_reading() && (address_ < 0 || address_ > 0x7F || lines_ < 1 || lines_ > 2 || shift_ < 0)) {
      throw emu::StateError("state: the HD44780 is out of range");
    }
  });
}

} // namespace vitrine::devices

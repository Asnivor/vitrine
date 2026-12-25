// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pcw16/anne.h"

#include <algorithm>
#include <bit>

namespace vitrine::cores::pcw16 {

// ---- the picture ----

namespace {

// The outputs have three levels: low, floating at the middle, and high.
enum class Level : std::uint8_t { kLow, kMiddle, kHigh };

struct Colour {
  Level green, red, blue;
};

constexpr Level O = Level::kLow;
constexpr Level Z = Level::kMiddle;
constexpr Level I = Level::kHigh;
constexpr std::array<Colour, 32> kColours{{
    {Z, Z, Z}, {Z, Z, Z}, {O, Z, Z}, {O, Z, Z}, {Z, Z, Z}, {Z, Z, Z}, {I, Z, Z}, {I, Z, Z},
    {O, O, Z}, {O, O, O}, {O, Z, I}, {O, O, I}, {O, Z, O}, {O, I, O}, {O, I, Z}, {O, I, I},
    {I, O, Z}, {I, O, O}, {I, Z, I}, {I, O, I}, {I, Z, O}, {I, I, O}, {I, I, Z}, {I, I, I},
    {Z, O, Z}, {Z, O, O}, {Z, Z, I}, {Z, O, I}, {Z, Z, O}, {Z, I, O}, {Z, I, Z}, {Z, I, I},
}};

constexpr int volume(Level level) { return level == Level::kLow ? 0x00 : level == Level::kMiddle ? 0x80 : 0xFF; }

constexpr std::uint32_t rgb(int red, int green, int blue) {
  return 0xFF000000 | static_cast<std::uint32_t>(red << 16 | green << 8 | blue);
}

constexpr std::uint8_t kReverse = 0x80;
constexpr std::uint8_t kShow = 0x40;
constexpr std::uint8_t kBorderColour = 0x1F;
constexpr std::size_t kRowBytes = 80;

} // namespace

Picture::Picture(bool colour) : pixels_(static_cast<std::size_t>(kWidth) * kHeight, rgb(0, 0, 0)) {
  for (std::size_t i = 0; i < shades_.size(); ++i) {
    const Colour& c = kColours[i];
    // The monitor of the machine as sold has only the green output.
    shades_[i] = colour ? rgb(volume(c.red), volume(c.green), volume(c.blue))
                        : rgb(volume(c.green), volume(c.green), volume(c.green));
  }
}

void Picture::reset() {
  palette_.fill(0);
  control_ = 0;
  driven_ = false;
}

void Picture::draw_line(int line, std::span<const std::uint8_t> ram) {
  const int row = line < kActiveLines + kBorder ? line + kBorder : line - (kFrameLines - kBorder);
  if (row < 0 || row >= kHeight || (line >= kActiveLines + kBorder && line < kFrameLines - kBorder)) {
    return;
  }
  const auto out = std::span(pixels_).subspan(static_cast<std::size_t>(row) * kWidth, kWidth);
  if (!driven_) {
    std::fill(out.begin(), out.end(), rgb(0, 0, 0));
    return;
  }
  const bool reverse = (control_ & kReverse) != 0;
  const std::uint32_t border = shade(reverse ? palette_[1] : control_ & kBorderColour);
  std::fill(out.begin(), out.end(), border);
  if (line >= kActiveLines || (control_ & kShow) == 0) {
    return;
  }
  const std::size_t entry = kPointers + static_cast<std::size_t>(line) * 2;
  const unsigned pointer = ram[entry] | static_cast<unsigned>(ram[entry + 1]) << 8;
  const std::size_t page = (pointer << 4) & 0x30000; // the low 16 bits alone count on
  std::size_t address = (pointer << 4) & 0xFFFF;
  std::uint32_t* to = out.data() + kBorder;
  for (std::size_t i = 0; i < kRowBytes; ++i, address = (address + 1) & 0xFFFF) {
    const unsigned byte = ram[page | address];
    switch (pointer >> 14) {
    case 0:
      for (int bit = 7; bit >= 0; --bit) {
        *to++ = shade(palette_[(byte >> bit & 1) ^ (reverse ? 1U : 0U)]);
      }
      break;
    case 1:
      for (int bit = 6; bit >= 0; bit -= 2) {
        to = std::fill_n(to, 2, shade(palette_[byte >> bit & 3]));
      }
      break;
    default:
      to = std::fill_n(to, 4, shade(palette_[byte >> 4]));
      to = std::fill_n(to, 4, shade(palette_[byte & 15]));
      break;
    }
  }
}

void Picture::sync_state(emu::StateArchive& archive) {
  archive.section("picture", 1, [&] {
    archive.sync_array("palette", std::span(palette_));
    archive.sync("control", control_);
    archive.sync("driven", driven_);
    archive.sync_array("pixels", std::span(pixels_));
  });
}

// ---- the keyboard's port ----

void KeyboardPort::reset() { *this = {}; }

// The interface is ready for another byte.
void KeyboardPort::release() {
  busy_ = false;
  sending_ = false;
  interrupt_ = false;
}

std::uint8_t KeyboardPort::read_data() {
  release();
  return data_;
}

void KeyboardPort::write_data(std::uint8_t value) {
  data_ = value;
  parity_ = false;
  stop_ = true;
}

std::uint8_t KeyboardPort::status() const {
  return static_cast<std::uint8_t>((parity_ ? 0x80 : 0) | (stop_ ? 0x40 : 0) | (busy_ ? 0x10 : 0) | (hold_ ? 0x02 : 0) |
                                   (transmit_ ? 0x01 : 0));
}

void KeyboardPort::write_control(std::uint8_t value) {
  if ((value & 0x80) != 0) {
    parity_ = true;
  }
  const bool held = hold_;
  hold_ = (value & 0x02) != 0;
  transmit_ = (value & 0x01) != 0;
  if ((value & 0x04) != 0) {
    release();
  }
  if (transmit_ && held && !hold_) {
    sending_ = true; // the start bit is on the line, and now the clock is free
  } else if (!transmit_) {
    sending_ = false;
  }
}

void KeyboardPort::step(devices::AtKeyboard& keyboard) {
  if (sending_) {
    if (!busy_) {
      busy_ = true;
    } else {
      keyboard.receive(data_);
      sending_ = false;
      interrupt_ = true;
    }
    return;
  }
  if (hold_ || transmit_ || interrupt_) {
    return;
  }
  if (busy_) {
    interrupt_ = true;
  } else if (keyboard.has_byte()) {
    data_ = keyboard.take_byte();
    parity_ = (std::popcount(data_) & 1) == 0;
    stop_ = true;
    busy_ = true;
  }
}

void KeyboardPort::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard_port", 1, [&] {
    archive.sync("data", data_);
    archive.sync("parity", parity_);
    archive.sync("stop", stop_);
    archive.sync("busy", busy_);
    archive.sync("hold", hold_);
    archive.sync("transmit", transmit_);
    archive.sync("sending", sending_);
    archive.sync("interrupt", interrupt_);
  });
}

// ---- the clock ----

void Clock::set(const Calendar& time) {
  constexpr int kFirstYear = 1980;
  *this = {};
  second_ = time.second;
  minute_ = time.minute;
  hour_ = time.hour;
  day_ = time.day;
  month_ = time.month;
  year_ = static_cast<std::uint8_t>((time.year - kFirstYear) & 0x7F);
}

int Clock::days() const {
  if (month_ == 2) {
    return (year_ & 3) == 0 ? 29 : 28;
  }
  return month_ == 4 || month_ == 6 || month_ == 9 || month_ == 11 ? 30 : 31;
}

void Clock::tick() {
  if (!running_ || ++fraction_ != 0) {
    return;
  }
  if (++second_ < 60) {
    return;
  }
  second_ = 0;
  if (++minute_ < 60) {
    return;
  }
  minute_ = 0;
  if (++hour_ < 24) {
    return;
  }
  hour_ = 0;
  if (++day_ <= days()) {
    return;
  }
  day_ = 1;
  if (++month_ <= 12) {
    return;
  }
  month_ = 1;
  year_ = (year_ + 1) & 0x7F;
}

std::uint8_t Clock::read(int reg) const {
  switch (reg) {
  case 0:
    return fraction_;
  case 1:
    return second_;
  case 2:
    return minute_;
  case 3:
    return hour_;
  case 4:
    return day_;
  case 5:
    return month_;
  default:
    return static_cast<std::uint8_t>(year_ | (running_ ? 0 : 0x80));
  }
}

void Clock::write(int reg, std::uint8_t value) {
  switch (reg) {
  case 0:
    running_ = (value & 1) != 0;
    if (!running_) {
      fraction_ = 0;
    }
    break;
  case 1:
    second_ = value & 0x3F;
    break;
  case 2:
    minute_ = value & 0x3F;
    break;
  case 3:
    hour_ = value & 0x1F;
    break;
  case 4:
    day_ = value & 0x1F;
    break;
  case 5:
    month_ = value & 0x0F;
    break;
  default:
    year_ = value & 0x7F;
    break;
  }
}

void Clock::sync_state(emu::StateArchive& archive) {
  archive.section("clock", 1, [&] {
    archive.sync("running", running_);
    archive.sync("fraction", fraction_);
    archive.sync("second", second_);
    archive.sync("minute", minute_);
    archive.sync("hour", hour_);
    archive.sync("day", day_);
    archive.sync("month", month_);
    archive.sync("year", year_);
  });
}

} // namespace vitrine::cores::pcw16

// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/sega/sms_m.cpp (see gear.h), copyright-holders Wilbert Pol, Charles
// MacDonald, Mathis Rosenhauer, Brad Oliver, Michael Luong, Fabio Priuli, Enik Land

#include "cores/sms/gear.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::sms {

// ---- the socket ----

std::uint8_t GearSocket::lines(std::uint8_t inputs) const {
  return static_cast<std::uint8_t>(((data_ & ~inputs_) | (inputs & inputs_)) & kLines);
}

std::uint8_t GearSocket::read(std::uint8_t port, std::uint8_t inputs, std::int64_t clock) const {
  constexpr std::uint8_t kSending = 0x01;
  constexpr std::uint8_t kNothing = 0xFF;
  switch (port) {
  case 1:
    return static_cast<std::uint8_t>((data_ & ~kLines) | lines(inputs));
  case 2:
    return inputs_;
  case 3:
    return sent_;
  case 5:
    return static_cast<std::uint8_t>(control_ | (clock < sent_at_ ? kSending : 0));
  default:
    return kNothing;
  }
}

void GearSocket::write(std::uint8_t port, std::uint8_t value, std::int64_t clock) {
  constexpr std::uint8_t kCanSend = 0x10;
  constexpr std::uint8_t kWritable = 0xF8;
  constexpr int kClock = 3'579'545;
  constexpr int kBits = 10; // with the start and the stop
  constexpr std::array<int, 4> kSpeeds = {4800, 2400, 1200, 300};
  switch (port) {
  case 1:
    data_ = value;
    break;
  case 2:
    inputs_ = value;
    break;
  case 3:
    sent_ = value;
    if ((control_ & kCanSend) != 0) {
      sent_at_ = clock + kClock * std::int64_t{kBits} / kSpeeds[control_ >> 6];
    }
    break;
  case 5:
    control_ = value & kWritable;
    break;
  default:
    break;
  }
}

void GearSocket::sync_state(emu::StateArchive& archive) {
  archive.section("gear_socket", 1, [&] {
    archive.sync("data", data_);
    archive.sync("inputs", inputs_);
    archive.sync("sent", sent_);
    archive.sync("control", control_);
    archive.sync("sent_at", sent_at_);
  });
}

// ---- the screen ----

namespace {

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::size_t kDots = static_cast<std::size_t>(GearScreen::kWidth) * GearScreen::kHeight;

// A row of 160 dots from 240: two dots, which are six stripes, show three, each on two stripes.
void shrink_row(const std::uint32_t* from, std::span<std::uint32_t, GearScreen::kWidth> to) {
  constexpr std::uint32_t kRed = 0x00FF0000;
  constexpr std::uint32_t kGreen = 0x0000FF00;
  constexpr std::uint32_t kBlue = 0x000000FF;
  for (std::size_t dot = 0; dot < to.size(); dot += 2) {
    to[dot] = (from[0] & (kRed | kGreen)) | (from[1] & kBlue);
    to[dot + 1] = (from[1] & kRed) | (from[2] & (kGreen | kBlue));
    from += 3;
  }
}

} // namespace

GearScreen::GearScreen() : now_(kDots, kBlack) {}

void GearScreen::set_slow(bool slow) {
  slow_ = slow;
  before_.assign(slow ? kDots : 0, kBlack);
  mixed_.assign(slow ? kDots : 0, kBlack);
}

void GearScreen::show(const std::uint32_t* first, std::ptrdiff_t pitch) {
  for (std::ptrdiff_t row = 0; row < kHeight; ++row) {
    std::copy_n(first + row * pitch, kWidth, now_.begin() + row * kWidth);
  }
  finish();
}

// Each line is made of four: the two in the middle count for a third, those beside them for a sixth.
void GearScreen::show_master_system(const std::uint32_t* picture, std::ptrdiff_t pitch) {
  constexpr std::ptrdiff_t kFirstDot = 8;    // of 256, of which 240 show
  constexpr std::ptrdiff_t kFirstLine = -12; // of 192, and 12 of the border on either side
  std::array<std::array<std::uint32_t, kWidth>, 4> rows{};
  for (std::ptrdiff_t row = 0; row < kHeight; ++row) {
    const std::ptrdiff_t first = kFirstLine + row / 2 * 3 + row % 2 - 1;
    for (std::size_t line = 0; line < rows.size(); ++line) {
      shrink_row(picture + (first + static_cast<std::ptrdiff_t>(line)) * pitch + kFirstDot, rows[line]);
    }
    for (std::size_t dot = 0; dot < static_cast<std::size_t>(kWidth); ++dot) {
      std::uint32_t colour = kBlack;
      for (const unsigned shift : {0U, 8U, 16U}) {
        const auto part = [&](std::size_t line) { return rows[line][dot] >> shift & 0xFF; };
        colour |= (part(0) + 2 * part(1) + 2 * part(2) + part(3)) / 6 << shift;
      }
      now_[static_cast<std::size_t>(row) * kWidth + dot] = colour;
    }
  }
  finish();
}

void GearScreen::finish() {
  if (!slow_) {
    return;
  }
  constexpr std::uint32_t kUpperBits = 0x00FEFEFE;
  for (std::size_t dot = 0; dot < kDots; ++dot) {
    const std::uint32_t both = now_[dot] & before_[dot];
    const std::uint32_t either = now_[dot] ^ before_[dot];
    mixed_[dot] = (both + ((either & kUpperBits) >> 1)) | kBlack; // the mean of each colour
  }
  before_ = now_;
}

} // namespace vitrine::cores::sms

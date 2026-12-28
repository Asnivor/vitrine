// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/casio/pv1000.cpp (NEC D65010G031), copyright-holders Wilbert Pol, with the
// sound's analysis by David Viens and lidnariq

#include "cores/pv1000/gate_array.h"

#include <algorithm>
#include <span>
#include <string>

namespace vitrine::cores::pv1000 {
namespace {

constexpr int kDotsBefore = 8; // black, on each side
constexpr int kFirstColumn = 2;
constexpr int kLastColumn = 29;
constexpr int kColumns = 32;
constexpr std::size_t kCharacterBytes = 32; // eight that aren't shown, then eight each for red, green and blue
constexpr std::size_t kFirstPlane = 8;
constexpr std::size_t kOwnCharacters = 0x400; // the RAM's upper half
constexpr std::uint8_t kFirstOwn = 0xE0;
constexpr std::uint32_t kBlack = 0xFF000000U;

// Red, green and blue, a bit each.
constexpr std::uint32_t colour(int index) {
  return kBlack | ((index & 1) != 0 ? 0xFF0000U : 0U) | ((index & 2) != 0 ? 0x00FF00U : 0U) |
         ((index & 4) != 0 ? 0x0000FFU : 0U);
}

} // namespace

GateArray::GateArray(const std::array<std::uint8_t, 0x800>& ram)
    : ram_(ram), pixels_(static_cast<std::size_t>(kWidth) * kHeight, kBlack) {}

void GateArray::reset() {
  enabled_ = 0;
  requests_ = 0;
  bank_ = 0;
  all_from_rom_ = false;
  dark_ = false;
  border_ = 0;
  mixer_ = 0;
  voices_ = {};
}

void GateArray::event() {
  const int start = line_ * kLineTicks;
  if (next_event_ == start + kPictureEnd) {
    if (line_ < kHeight) {
      draw_line();
    }
    next_event_ = start + kRequestAt;
    return;
  }
  request();
  ++line_;
  next_event_ = line_ * kLineTicks + kPictureEnd;
}

// Sixteen requests a frame while there is no picture, every fourth line, and one more with the last of them.
void GateArray::request() {
  constexpr int kLast = 20;
  constexpr int kFirst = 222;
  constexpr int kBeforeEnd = 258;
  const bool scan =
      line_ <= kLast ? line_ % 4 == 0 : line_ >= kFirst && line_ <= kBeforeEnd && (line_ - kFirst) % 4 == 0;
  if (scan) {
    requests_ |= kScan & enabled_;
  }
  if (line_ == kLast) {
    requests_ |= kFrameEnd & enabled_;
  }
}

void GateArray::draw_line() {
  std::uint32_t* out = &pixels_[static_cast<std::size_t>(line_) * kWidth];
  std::fill(out + kDotsBefore, out + kWidth - kDotsBefore, colour(border_));
  const int y = line_ - kTop;
  if (dark_ || y < 0 || y >= kRows * 8) {
    return;
  }
  out += kDotsBefore;
  const std::size_t row = static_cast<std::size_t>(y / 8) * kColumns;
  const auto line = static_cast<std::size_t>(y % 8);
  for (int column = kFirstColumn; column <= kLastColumn; ++column) {
    const std::uint8_t code = ram_[row + static_cast<std::size_t>(column)];
    std::array<unsigned, 3> planes{};
    for (std::size_t plane = 0; plane < planes.size(); ++plane) {
      if (code < kFirstOwn || all_from_rom_) {
        const std::size_t character = (static_cast<std::size_t>(bank_) << 8) | code;
        planes[plane] = read_pattern(character * kCharacterBytes + kFirstPlane + plane * 8 + line);
      } else {
        const auto character = static_cast<std::size_t>(code - kFirstOwn);
        planes[plane] = ram_[kOwnCharacters + character * kCharacterBytes + kFirstPlane + plane * 8 + line];
      }
    }
    for (int bit = 7; bit >= 0; --bit) {
      const auto index =
          ((planes[0] >> bit) & 1U) | (((planes[1] >> bit) & 1U) << 1) | (((planes[2] >> bit) & 1U) << 2);
      *out++ = colour(static_cast<int>(index));
    }
  }
}

void GateArray::write(int port, std::uint8_t value) {
  switch (port) {
  case 0:
  case 1:
  case 2: {
    constexpr unsigned kPeriod = 0x3F;
    Voice& voice = voices_[static_cast<std::size_t>(port)];
    const auto period = static_cast<std::uint8_t>(~value & kPeriod);
    if (period == 0 && voice.period != 0) {
      voice.high = !voice.high; // it turns once more and then stands still
    }
    voice.period = period;
    break;
  }
  case 3:
    mixer_ = value;
    break;
  case 4:
    enabled_ = value & (kFrameEnd | kScan);
    requests_ &= enabled_;
    break;
  case 5:
    requests_ &= static_cast<std::uint8_t>(~kFrameEnd);
    break;
  case 7:
    bank_ = value >> 5;
    all_from_rom_ = (value & 0x10) != 0;
    dark_ = (value & 0x08) != 0;
    border_ = value & 7;
    break;
  default: // 6 is where its RAM is, which nothing else than B8h is known for
    break;
  }
}

void GateArray::sound_tick(devices::StereoSynth& synth, std::uint32_t time) {
  for (Voice& voice : voices_) {
    ++voice.count;
    if (voice.period > 0 && voice.count >= voice.period) {
      voice.count = 0;
      voice.high = !voice.high;
    }
  }
  constexpr std::uint8_t kOn = 2;
  constexpr std::uint8_t kMixed = 1; // the first two against their neighbours
  constexpr std::array<int, 3> kLevels = {4096, 6144, 8192};
  int level = 0;
  if ((mixer_ & kOn) != 0) {
    const bool mixed = (mixer_ & kMixed) != 0;
    const bool first = mixed ? voices_[0].high != voices_[1].high : voices_[0].high;
    const bool second = mixed ? voices_[1].high != voices_[2].high : voices_[1].high;
    level = (first ? kLevels[0] : 0) + (second ? kLevels[1] : 0) + (voices_[2].high ? kLevels[2] : 0);
  }
  level = level * volume_ / 100;
  if (level != level_) {
    synth.add_delta(time, level - level_, level - level_);
    level_ = level;
  }
}

void GateArray::sync_state(emu::StateArchive& archive) {
  archive.section("gate_array", 1, [&] {
    archive.sync("line", line_);
    archive.sync("next_event", next_event_);
    archive.sync("enabled", enabled_);
    archive.sync("requests", requests_);
    archive.sync("bank", bank_);
    archive.sync("all_from_rom", all_from_rom_);
    archive.sync("dark", dark_);
    archive.sync("border", border_);
    archive.sync("mixer", mixer_);
    archive.sync("level", level_);
    for (std::size_t index = 0; index < voices_.size(); ++index) {
      Voice& voice = voices_[index];
      const std::string name = "voice" + std::to_string(index);
      archive.sync(name + ".count", voice.count);
      archive.sync(name + ".period", voice.period);
      archive.sync(name + ".high", voice.high);
    }
    archive.sync_array("pixels", std::span(pixels_));
  });
}

} // namespace vitrine::cores::pv1000

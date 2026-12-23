// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The attributes' meaning on each display is documented by GPMD85Emulator (ScreenPMD85.cpp and Settings.cpp, MIT,
// Copyright (c) Roman Bórik and Martin Bórik).

#include "cores/pmd85/video.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::pmd85 {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kDim = 0xFFA8A8A8;
constexpr std::uint32_t kRed = 0xFFFF0000;
constexpr std::uint32_t kGreen = 0xFF00FF00;
constexpr std::uint32_t kBlue = 0xFF0000FF;
constexpr std::uint32_t kYellow = 0xFFFFFF00;
constexpr std::uint32_t kCyan = 0xFF00FFFF;
constexpr std::uint32_t kMagenta = 0xFFFF00FF;

constexpr std::array<std::uint32_t, 4> kRgbColours = {kGreen, kYellow, kCyan, kWhite};
constexpr std::array<std::uint32_t, 4> kNewRgbColours = {kGreen, kRed, kBlue, kMagenta}; // the PMD 85-3's
constexpr std::array<std::uint32_t, 8> kAceColours = {kBlack, kRed, kBlue, kMagenta, kGreen, kYellow, kCyan, kWhite};

constexpr int kDimBit = 1; // of the two attribute bits
constexpr int kBlinkBit = 2;
constexpr int kBlinkHalf = 25; // frames: once a second

int attribute(std::uint8_t byte) { return byte >> 6; }

} // namespace

Video::Video(bool new_colours)
    : framebuffer_(static_cast<std::size_t>(kWidth) * kHeight, kBlack), new_colours_(new_colours) {}

void Video::power_on() { blink_frames_ = 0; }

void Video::end_frame() { blink_frames_ = (blink_frames_ + 1) % (2 * kBlinkHalf); }

std::uint32_t Video::colour(int line, int column, std::span<const std::uint8_t> memory) const {
  const auto at = [&](int row) { return attribute(memory[static_cast<std::size_t>(row * kLineBytes + column)]); };
  const int own = at(line);
  switch (display_) {
  case Display::kTelevision:
    if ((own & kBlinkBit) != 0 && blink_frames_ >= kBlinkHalf) {
      return kBlack;
    }
    return (own & kDimBit) != 0 ? kDim : kWhite;
  case Display::kRgb:
    return (new_colours_ ? kNewRgbColours : kRgbColours)[static_cast<std::size_t>(own)];
  case Display::kColorAce:
    break;
  }
  const int other = at(line ^ 1);
  return kAceColours[static_cast<std::size_t>(own | other | ((own & other) != 0 ? 0 : 4))];
}

void Video::draw_until(int clock, std::span<const std::uint8_t> memory) {
  const int end = std::min(clock / kClocksPerByte, kPictureLines * kLineBytes);
  while (place_ < end) {
    const int line = place_ / kLineBytes;
    const int column = place_ % kLineBytes;
    if (column >= kPictureBytes) {
      place_ += kLineBytes - column;
      continue;
    }
    const std::uint8_t byte = memory[static_cast<std::size_t>(place_)];
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kBorder) * kWidth + kBorder +
                         static_cast<std::ptrdiff_t>(column) * kDotsPerByte;
    const std::uint32_t lit = (byte & 0x3F) != 0 ? colour(line, column, memory) : kBlack;
    for (int dot = 0; dot < kDotsPerByte; ++dot) {
      out[dot] = ((byte >> dot) & 1) != 0 ? lit : kBlack;
    }
    ++place_;
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] { archive.sync("blink_frames", blink_frames_); });
}

} // namespace vitrine::cores::pmd85

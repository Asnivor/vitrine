// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/tiki100/video.h"

#include <algorithm>

namespace vitrine::cores::tiki100 {
namespace {

// The dots are 20 MHz and the CPU 4: a group of 16 dots is 16/5 of a cycle.
constexpr int kDotsPerCycle = 5;

constexpr std::uint8_t kWriteColour = 0x80; // of the mode register: put the colour in the palette, once a line
constexpr int kResolutionShift = 4;

// The picture's shape on a 4:3 monitor: 51.2 of the line's 52 us and 256 of the field's 287.5 lines.
constexpr int kVirtualWidth = 1024;
constexpr int kVirtualHeight = 695;

std::uint32_t pixel_of(std::uint8_t written) {
  // the outputs are inverted: RRRGGGBB
  const auto value = static_cast<std::uint8_t>(~written);
  const std::uint32_t red = (value >> 5) * 255u / 7u;
  const std::uint32_t green = (value >> 2 & 7) * 255u / 7u;
  const std::uint32_t blue = (value & 3) * 255u / 3u;
  return 0xFF000000u | red << 16 | green << 8 | blue;
}

} // namespace

Video::Video() : picture_(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000u) { power_on(); }

void Video::power_on() {
  memory_.fill(0);
  palette_.fill(0xFF);
  pixels_of_.fill(pixel_of(0xFF));
  mode_ = 0;
  colour_ = 0;
  scroll_ = 0;
  latch_ = 0;
}

void Video::set_mode(int now, std::uint8_t value) {
  run_until(now);
  mode_ = value;
}

void Video::set_scroll(int now, std::uint8_t value) {
  run_until(now);
  scroll_ = value;
}

int Video::wait_cycles(int now) {
  // The handbook gives one or two cycles ("med en eller to klokkeperioder"). Which half is the CPU's is a guess.
  const int dot = now * kDotsPerCycle % kGroupDots;
  return dot < kGroupDots / 2 ? 1 : 2;
}

void Video::run_until(int now) {
  const int target = std::min(now * kDotsPerCycle / kGroupDots, kGroupsPerLine * kLines);
  while (group_ < target) {
    const int line = group_ / kGroupsPerLine;
    const int column = group_ % kGroupsPerLine;
    if (line < kHeight && column < kGroupsShown) {
      draw_group(line, column);
    }
    if (column == kGroupsPerLine - 1 && (mode_ & kWriteColour) != 0) {
      // the palette is written at the end of every line's blanking for as long as the bit is set
      const std::size_t entry = mode_ & 0x0F;
      palette_[entry] = colour_;
      pixels_of_[entry] = pixel_of(colour_);
    }
    ++group_;
  }
}

void Video::draw_group(int line, int column) {
  const int resolution = mode_ >> kResolutionShift & 3; // 0: the latch keeps its pixel
  const std::size_t at =
      (static_cast<std::size_t>((line + scroll_) & 0xFF) << 7) | static_cast<std::size_t>(column << 1);
  // what is shifted in behind the data is a pattern of 32 dots; a palette set for the mode hides it
  const std::uint32_t behind = (column & 2) != 0 ? 0xFFFF0000u : 0;
  const std::uint32_t shifter = static_cast<std::uint32_t>(memory_[at + 1] << 8 | memory_[at]) | behind;
  const int pixel_dots = resolution == 0 ? kGroupDots : 1 << (resolution - 1);
  const auto latch = [&](int dot) {
    if (resolution != 0) {
      latch_ = static_cast<std::uint8_t>(shifter >> dot & 0x0F);
    }
  };
  if (!render_) {
    latch(kGroupDots - pixel_dots); // the last, which the next mode may keep
    return;
  }
  std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(line) * kWidth + column * kGroupDots;
  for (int dot = 0; dot < kGroupDots; dot += pixel_dots) {
    latch(dot);
    std::fill_n(out + dot, pixel_dots, pixels_of_[latch_]);
  }
}

void Video::end_frame() {
  run_until(kFrameCycles);
  group_ = 0;
}

emu::VideoView Video::view() const {
  return {.pixels = picture_.data(),
          .width = kWidth,
          .height = kHeight,
          .pitch = kWidth,
          .virtual_width = kVirtualWidth,
          .virtual_height = kVirtualHeight};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("tiki100_video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("mode", mode_);
    archive.sync("colour", colour_);
    archive.sync("scroll", scroll_);
    archive.sync("latch", latch_);
    archive.sync("group", group_);
  });
  if (archive.is_reading()) {
    std::ranges::transform(palette_, pixels_of_.begin(), pixel_of);
  }
}

} // namespace vitrine::cores::tiki100

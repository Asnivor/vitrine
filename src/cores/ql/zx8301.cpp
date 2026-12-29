// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/sinclair/zx8301.cpp (the display modes and the control register)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/ql/zx8301.h"

#include <algorithm>

namespace vitrine::cores::ql {
namespace {

// A television shows 52 us of the line, 520 pixels; a little more is kept so the picture's own edges are clear.
constexpr int kSideBorder = 16;
constexpr int kPicture = 512;
constexpr int kWidth = kPicture + 2 * kSideBorder;
constexpr int kSlotPixels = 16;
constexpr int kTallest = 288;
constexpr std::uint32_t kBlack = 0xff000000u;

constexpr std::uint8_t kBlank = 0x02;
constexpr std::uint8_t kEightColours = 0x08;
constexpr std::uint8_t kSixtyHertz = 0x40; // set by the US ROM for a 525-line television
constexpr std::uint8_t kSecondScreen = 0x80;

// About two changes a second: MAME's rate, in frames.
constexpr std::uint32_t kFlashFrames = 25;

constexpr std::uint32_t colour(int grb) {
  return 0xff000000u | ((grb & 2) != 0 ? 0xff0000u : 0u) | ((grb & 4) != 0 ? 0x00ff00u : 0u) |
         ((grb & 1) != 0 ? 0x0000ffu : 0u);
}

} // namespace

Zx8301::Zx8301() : screen_(static_cast<std::size_t>(kWidth * kTallest), kBlack) {}

void Zx8301::reset() { control_ = 0; }

void Zx8301::draw_slot(int line, int slot, std::span<const std::uint8_t> ram) {
  auto* out = screen_.data() + (line + border_lines()) * kWidth + kSideBorder + slot * kSlotPixels;
  if ((control_ & kBlank) != 0) {
    std::fill_n(out, kSlotPixels, colour(0));
    return;
  }
  const auto* in = ram.data() + ((control_ & kSecondScreen) != 0 ? 0x8000 : 0) + line * 128 + slot * 4;
  for (int word = 0; word < 2; ++word) {
    unsigned high = in[2 * word];
    unsigned low = in[2 * word + 1];
    if ((control_ & kEightColours) == 0) {
      for (int i = 0; i < 8; ++i, high <<= 1, low <<= 1) {
        // Red and green together are shown as white.
        const int green = (high & 0x80) != 0 ? 4 : 0;
        const int red = (low & 0x80) != 0 ? 2 : 0;
        *out++ = colour(green + red == 6 ? 7 : green + red);
      }
      continue;
    }
    const bool flash_now = (frames_ / kFlashFrames & 1) != 0;
    for (int i = 0; i < 4; ++i, high <<= 2, low <<= 2) {
      const auto own = static_cast<std::uint8_t>(((high & 0x80) >> 5) | ((low & 0xc0) >> 6));
      const std::uint8_t shown = flashing_ && flash_now ? flash_colour_ : own;
      if ((high & 0x40) != 0) {
        flashing_ = !flashing_;
        flash_colour_ = own;
      }
      *out++ = colour(shown);
      *out++ = colour(shown);
    }
  }
}

bool Zx8301::advance(int cycles, std::span<const std::uint8_t> ram) {
  cycle_ += cycles;
  bool ended = false;
  while (cycle_ >= next_slot_) {
    if (next_slot_ == frame_cycles()) {
      cycle_ -= frame_cycles();
      next_slot_ = 0;
      ++frames_;
      ended = true;
      if (const bool sixty = (control_ & kSixtyHertz) != 0; sixty != sixty_) {
        sixty_ = sixty;
        std::ranges::fill(screen_, kBlack);
      }
      continue;
    }
    const int line = next_slot_ / kLineCycles;
    const int slot = next_slot_ % kLineCycles / kSlotCycles;
    if (slot == 0) {
      flashing_ = false;
    }
    if (slot < 32 && on_picture(line)) {
      draw_slot(line - first_line(), slot, ram);
    }
    next_slot_ += kSlotCycles;
  }
  return ended;
}

emu::VideoView Zx8301::video() const {
  const int height = picture_lines() + 2 * border_lines();
  // Square pixels at 10 MHz: PAL's are 14.75 MHz, NTSC's 12.27 MHz, both for a pair of field lines.
  emu::VideoView view{screen_.data(), kWidth, height, kWidth, sixty_ ? kWidth * 27 / 22 : kWidth * 59 / 40, 2 * height};
  view.used = {kSideBorder, border_lines(), kPicture, picture_lines()};
  return view;
}

void Zx8301::sync_state(emu::StateArchive& archive) {
  archive.section("ZX8301", 1, [&] {
    archive.sync("Control", control_);
    archive.sync("SixtyHertz", sixty_);
    archive.sync("Cycle", cycle_);
    archive.sync("NextSlot", next_slot_);
    archive.sync("Frames", frames_);
    archive.sync("Flashing", flashing_);
    archive.sync("FlashColour", flash_colour_);
    archive.sync_array("Screen", std::span(screen_));
  });
}

} // namespace vitrine::cores::ql

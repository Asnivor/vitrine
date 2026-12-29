// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: TheByteAttic/CERBERUS2100 @ 56328e71c75e352f5b624a84fc5a25493b8cf233 CPLD_Files/FATSCUNK.PLD,
//   FATCAVIA.PLD and FATSPACER.PLD (MIT, Copyright (c) 2023-2024 Bernardo Kastrup)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors; the counters
//   and equations read as code that draws the frame as it is scanned.

#include "cores/cerberus/video.h"

#include "emu/state_archive.h"

namespace vitrine::cerberus {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kRed = 0xFFFF0000;
constexpr std::uint32_t kGreen = 0xFF00FF00;
constexpr std::uint32_t kBlue = 0xFF0000FF;
constexpr std::uint32_t kYellow = 0xFFFFFF00;
constexpr std::uint32_t kCyan = 0xFF00FFFF;
constexpr std::uint32_t kMagenta = 0xFFFF00FF;

// Tokens 8 to 31 (the graphic characters) take the six colours in this order; everything else is white, as the
// equations in FATSCUNK.PLD have it (seen in one-headed-dog's draw_screen too).
constexpr std::array<std::uint32_t, 6> kGraphicsColours{kGreen, kRed, kBlue, kYellow, kCyan, kMagenta};

} // namespace

Video::Video(std::uint8_t* memory) : memory_(memory), pixels_(kActivePixels * kActiveLines, kBlack) {}

std::uint32_t Video::colour_of(std::uint8_t token) {
  if (token < 8 || token >= 32) {
    return kWhite;
  }
  return kGraphicsColours[(token - 8) % kGraphicsColours.size()];
}

void Video::restart_frame() {
  h_ = 0;
  v_ = 0;
  token_ = 0;
  row_ = 0;
  glyph_ = 0;
}

void Video::latch_cell() {
  // FAT-CAVIA addresses video memory at 40 tokens a line; VMA counts 0..1199 over the frame. The glyph row comes
  // from the passes counter: each of the 8 rows is scanned twice (LPC >> 1), and CCLK is 1/16 of the pixel clock.
  const int column = h_ / kCellPixels;
  const int row = v_ / kCellLines; // the token line, 0..29
  const std::uint16_t vma = static_cast<std::uint16_t>(row * kColumns + column);
  token_ = memory_[kVideoMemory + vma];
  row_ = static_cast<std::uint8_t>((v_ % kCellLines) / 2);
  glyph_ = memory_[kCharacterMemory + token_ * 8 + row_];
}

void Video::tick() {
  if (h_ < kActivePixels && v_ < kActiveLines) {
    if ((h_ % kCellPixels) == 0) {
      latch_cell();
    }
    // The shift register is loaded with the byte mirrored, and shifts one dot every two pixel clocks from its
    // least-significant bit: the byte's bit 7 comes out first, on the left.
    const int step = (h_ % kCellPixels) / 2;
    const bool dot = ((glyph_ >> (7 - step)) & 1) != 0;
    pixels_[static_cast<std::size_t>(v_) * kActivePixels + h_] = dot ? colour_of(token_) : kBlack;
  }
  ++h_;
  if (h_ == kLinePixels) {
    h_ = 0;
    ++v_;
    if (v_ == kLines) {
      v_ = 0;
    }
  }
}

bool Video::reading(std::uint16_t address) const {
  if (v_ >= kActiveLines || h_ >= kActivePixels) {
    return false; // DPMCE is high in the blanking intervals: the video port is off
  }
  return address == static_cast<std::uint16_t>(kVideoMemory + (v_ / kCellLines) * kColumns + h_ / kCellPixels) ||
         address == static_cast<std::uint16_t>(kCharacterMemory + token_ * 8 + row_);
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("Video", 1, [&] {
    archive.sync("h", h_);
    archive.sync("v", v_);
    archive.sync("token", token_);
    archive.sync("row", row_);
    archive.sync("glyph", glyph_);
  });
}

} // namespace vitrine::cerberus

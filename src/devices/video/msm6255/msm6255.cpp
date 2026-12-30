// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/video/msm6255.cpp (BSD-3-Clause, copyright-holders Curt Coder)

#include "devices/video/msm6255/msm6255.h"

#include <algorithm>

namespace vitrine::devices {

void Msm6255::reset() {
  index_ = 0;
  registers_.fill(0);
  frames_ = 0;
  cursor_shown_ = true;
}

void Msm6255::write_data(std::uint8_t value) {
  // the bits that each register has
  constexpr std::array<std::uint8_t, kRegisters> kBits = {0x7F, 0xF7, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  if (index_ < kRegisters) {
    registers_[index_] = value & kBits[index_];
  }
}

std::uint8_t Msm6255::read_data() const {
  return index_ >= kRegisters || index_ == kMode || index_ == kDown ? 0 : registers_[index_];
}

int Msm6255::lines() const {
  const int half = (registers_[kDown] & 0x7F) + 1;
  return 2 * half * (graphics() ? 1 : rows_of_character());
}

void Msm6255::draw_line(int line, std::span<const std::uint8_t> memory, std::span<std::uint8_t> dots) const {
  std::ranges::fill(dots, std::uint8_t{0});
  if (!display_on() || line >= lines()) {
    return;
  }
  const int rows = graphics() ? 1 : rows_of_character();
  const int raster = line % rows;
  const int across = bytes_per_line();
  const int start = registers_[kStartHigh] << 8 | registers_[kStartLow];
  const int cursor_at = registers_[kCursorHigh] << 8 | registers_[kCursorLow];
  const bool cursor_line = !graphics() && (registers_[kMode] & kCursorOn) != 0 && cursor_shown_ &&
                           raster >= registers_[kCursorShape] >> 4 && raster <= (registers_[kCursorShape] & 0x0F);
  std::size_t x = 0;
  for (int byte = 0; byte < across; ++byte) {
    const int address = start + line / rows * across + byte;
    const auto place = static_cast<std::size_t>(graphics() ? address : address << 4 | raster) & (memory.size() - 1);
    const int pattern = memory[place] ^ (cursor_line && address == cursor_at ? 0xFF : 0);
    for (int dot = 0; dot < dots_per_byte() && x < dots.size(); ++dot) {
      dots[x++] = static_cast<std::uint8_t>(pattern >> (7 - dot) & 1);
    }
  }
}

void Msm6255::end_frame() {
  const int mode = registers_[kMode];
  if ((mode & kCursorBlinks) == 0) {
    cursor_shown_ = true;
    frames_ = 0;
  } else if (++frames_ >= ((mode & kFastBlink) != 0 ? 16 : 32)) {
    cursor_shown_ = !cursor_shown_;
    frames_ = 0;
  }
}

void Msm6255::sync_state(emu::StateArchive& archive) {
  archive.section("msm6255", 1, [&] {
    archive.sync("index", index_);
    archive.sync_array("registers", std::span(registers_));
    archive.sync("frames", frames_);
    archive.sync("cursor_shown", cursor_shown_);
  });
}

} // namespace vitrine::devices

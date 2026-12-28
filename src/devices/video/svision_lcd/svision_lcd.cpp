// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/svision_lcd/svision_lcd.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {

void SvisionLcd::reset() {
  registers_.fill(0);
  display_on_ = false;
  glass_.fill(0);
  restart();
}

void SvisionLcd::set_display_on(bool on) {
  display_on_ = on;
  if (!on) {
    glass_.fill(0);
  }
}

void SvisionLcd::restart() {
  start_field();
  clocks_left_ = line_clocks();
}

void SvisionLcd::start_field() {
  line_ = 0;
  line_address_ = (registers_[YScroll] * kLineBytes) & (kVideoRamSize - 1);
  if (line_address_ == kWrapAt) {
    line_address_ = 0;
  }
}

void SvisionLcd::end_line(std::span<const std::uint8_t, kVideoRamSize> video_ram) {
  const int lines = registers_[YSize] != 0 ? registers_[YSize] : 256;
  if (display_on_) {
    const int width = std::min(registers_[XSize] & 0xFC, kWidth);
    // With fewer lines than the glass has, several of its rows are driven at once and show the same line.
    for (int row = line_; row < kHeight; row += lines) {
      std::uint8_t* out = glass_.data() + static_cast<std::ptrdiff_t>(row) * kWidth;
      for (int x = 0; x < width; ++x) {
        const int dot = registers_[XScroll] + x;
        const int address = (line_address_ + dot / 4) & (kVideoRamSize - 1);
        out[x] = static_cast<std::uint8_t>((video_ram[static_cast<std::size_t>(address)] >> ((dot & 3) * 2)) & 3);
      }
    }
  }
  // Past 192 dots the chip steps two lines' worth of memory for each line of the glass.
  line_address_ = (line_address_ + (registers_[XSize] > 0xC3 ? 2 * kLineBytes : kLineBytes)) & (kVideoRamSize - 1);
  if (line_address_ == kWrapAt) {
    line_address_ = 0;
  }
  if (++line_ >= lines) {
    start_field();
  }
  clocks_left_ = line_clocks();
}

void SvisionLcd::render(std::span<std::uint32_t> out) const {
  std::ranges::transform(glass_, out.begin(), [](std::uint8_t shade) { return kGreys[shade & 3]; });
}

void SvisionLcd::sync_state(emu::StateArchive& archive) {
  archive.section("svision_lcd", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("display_on", display_on_);
    archive.sync("line", line_);
    archive.sync("line_address", line_address_);
    archive.sync("clocks_left", clocks_left_);
    archive.sync_array("glass", std::span(glass_));
  });
}

} // namespace vitrine::devices

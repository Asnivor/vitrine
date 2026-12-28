// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/osi/osi_v.cpp (the character display modes, colour RAM and palette)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/osi/video.h"

namespace vitrine::cores::osi {

namespace {

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;
// MAME's osi630_palette: black, white, then the eight colours of the 630 board's attribute RAM.
constexpr std::array<std::uint32_t, 10> kColourPalette = {0xFF000000u, 0xFFFFFFFFu, 0xFFFFFF00u, 0xFFFF0000u,
                                                          0xFF00FF00u, 0xFF008000u, 0xFF0000FFu, 0xFFFF00FFu,
                                                          0xFF000080u, 0xFF000000u};
constexpr std::uint32_t kWhitePen = kWhite;

devices::CrtMonitor::Profile make_profile(int refresh_hz) {
  devices::CrtMonitor::Profile p;
  p.line_pixels = Video::kLineDots;
  p.buffer_width = Video::kLineDots;
  p.pixel_hz = Video::kLineDots * Video::kFieldLines * refresh_hz;
  p.h_pulse_centre = Video::kLineDots - (Video::kSyncStart + Video::kSyncEnd) / 2;
  p.field_lines = Video::kFieldLines;
  p.buffer_lines = 2 * Video::kFieldLines;
  p.trim_left = 0;
  p.trim_right = 0;
  p.trim_top = 0;
  p.trim_bottom = 0;
  return p;
}

std::uint32_t pen_colour(bool colour_model, bool colour_enable, std::uint8_t colour_ram, bool pixel) {
  if (!colour_enable) {
    return pixel ? kWhitePen : kBlack;
  }
  const bool inverted = (colour_ram & 0x01) != 0;
  if (pixel == inverted) {
    return kBlack;
  }
  const int pen = ((colour_ram >> 1) & 0x07) + 2;
  return colour_model ? kColourPalette[static_cast<std::size_t>(pen)] : kWhitePen;
}

} // namespace

Video::Video(int refresh_hz) : monitor_(make_profile(refresh_hz)) { active_.fill(kBlack); }

void Video::reset() {
  active_.fill(kBlack);
  monitor_.reset();
}

void Video::render(Model model, bool mode_64, bool colour_enable, std::span<const std::uint8_t> video_ram,
                   std::span<const std::uint8_t> colour_ram, std::span<const std::uint8_t> font, bool draw) {
  if (!draw) {
    return;
  }
  const bool colour_model = model == Model::Challenger;
  const bool wide_characters = model == Model::Uk101 || (colour_model && mode_64);
  if (wide_characters) {
    // 64 columns x 16 rows, 8 dots wide and 16 scanlines tall (each glyph row doubled).
    for (int y = 0; y < kActiveHeight; ++y) {
      const int row = y >> 4;
      const int line = (y >> 1) & 0x07;
      int address = row * 64;
      std::uint32_t* out = active_.data() + y * kActiveWidth;
      for (int column = 0; column < 64; ++column, ++address) {
        const std::uint8_t code = video_ram[static_cast<std::size_t>(address)];
        std::uint8_t bits = font[static_cast<std::size_t>(((static_cast<int>(code) << 3) | line) & 0x7FF)];
        const std::uint8_t attribute = colour_ram.empty() ? 0 : colour_ram[static_cast<std::size_t>(address)];
        for (int dot = 0; dot < 8; ++dot) {
          const bool pixel = (bits & 0x80) != 0;
          bits = static_cast<std::uint8_t>(bits << 1);
          out[column * 8 + dot] =
              colour_model ? pen_colour(true, colour_enable, attribute, pixel) : (pixel ? kWhitePen : kBlack);
        }
      }
    }
    return;
  }
  // 32 columns x 32 rows: each character 16 dots wide (the 8-dot glyph doubled) and 8 scanlines tall.
  for (int y = 0; y < kActiveHeight; ++y) {
    const int row = y >> 3;
    const int line = y & 0x07;
    int address = row * 32;
    std::uint32_t* out = active_.data() + y * kActiveWidth;
    for (int column = 0; column < 32; ++column, ++address) {
      const std::uint8_t code = video_ram[static_cast<std::size_t>(address)];
      std::uint8_t bits = font[static_cast<std::size_t>(((static_cast<int>(code) << 3) | line) & 0x7FF)];
      const std::uint8_t attribute = colour_ram.empty() ? 0 : colour_ram[static_cast<std::size_t>(address)];
      for (int dot = 0; dot < 8; ++dot) {
        const bool pixel = (bits & 0x80) != 0;
        bits = static_cast<std::uint8_t>(bits << 1);
        const std::uint32_t colour =
            colour_model ? pen_colour(true, colour_enable, attribute, pixel) : (pixel ? kWhitePen : kBlack);
        out[column * 16 + dot * 2] = colour;
        out[column * 16 + dot * 2 + 1] = colour;
      }
    }
  }
}

void Video::present(bool draw) {
  for (int line = 0; line < kFieldLines; ++line) {
    const bool v_sync = line < 3;
    const int y = line - kActiveTop;
    const std::uint32_t* row = y >= 0 && y < kActiveHeight ? active_.data() + y * kActiveWidth : nullptr;
    for (int dot = 0; dot < kLineDots; ++dot) {
      const bool h_sync = dot >= kSyncStart && dot < kSyncEnd;
      const int x = dot - kActiveLeft;
      const std::uint32_t colour = row != nullptr && x >= 0 && x < kActiveWidth ? row[x] : kBlack;
      monitor_.video_clock(colour, h_sync, v_sync, draw);
    }
  }
  monitor_.end_frame();
}

emu::VideoView Video::view() const {
  return {monitor_.picture().data(),
          monitor_.width(),
          monitor_.height(),
          monitor_.width(),
          monitor_.width(),
          monitor_.virtual_height(),
          2};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("Video", 1, [&] { monitor_.sync_state(archive); });
}

} // namespace vitrine::cores::osi

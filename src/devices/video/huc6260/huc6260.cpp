// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/pce/vdp/vce.cpp (the fastest dot clock, extra line), Copyright (c) 2004-2025
// ares team, Near et al (ISC, licenses/ares-ISC.txt)
#include "devices/video/huc6260/huc6260.h"

#include <algorithm>

namespace vitrine::devices {
namespace {
// H6-4. Each channel has three bits. Use integer luma for the monochrome output.
constexpr auto make_colours() {
  std::array<std::uint32_t, 1024> colours{};
  for (int code = 0; code < 512; ++code) {
    int green = (255 * (code >> 6) + 3) / 7;
    int red = (255 * ((code >> 3) & 7) + 3) / 7;
    int blue = (255 * (code & 7) + 3) / 7;
    int grey = (299 * red + 587 * green + 114 * blue + 500) / 1000;
    colours[code] = 0xff000000u | (red << 16) | (green << 8) | blue;
    colours[512 + code] = 0xff000000u | (grey * 0x010101);
  }
  return colours;
}
constexpr auto kColours = make_colours();
} // namespace

std::uint8_t HuC6260::read(int port) {
  switch (port & 7) {
  case 4: // CTR low
    return static_cast<std::uint8_t>(palette_[address_]);
  case 5: { // CTR high. Unused data lines read high.
    auto data = static_cast<std::uint8_t>(0xfe | (palette_[address_] >> 8));
    address_ = (address_ + 1) & 511;
    return data;
  }
  default:
    return 0xff;
  }
}

void HuC6260::write(int port, std::uint8_t data) {
  switch (port & 7) {
  case 0: // CR selects dot rate, extra scanline and monochrome.
    control_ = data;
    break;
  case 2: // CTA low
    address_ = (address_ & 256) | data;
    break;
  case 3: // CTA high
    address_ = (address_ & 255) | ((data & 1) << 8);
    break;
  case 4: // CTW low changes red, blue and the bottom two green bits immediately.
    palette_[address_] = (palette_[address_] & 256) | data;
    break;
  case 5: // CTW high completes green and advances CTA (H6-3).
    palette_[address_] = (palette_[address_] & 255) | ((data & 1) << 8);
    address_ = (address_ + 1) & 511;
    break;
  }
}

std::uint32_t HuC6260::colour(int index) const {
  return kColours[(palette_[index & 511] & 511) | ((control_ & 0x80) << 2)];
}

void HuC6260::render(std::span<const std::uint16_t> dots, std::span<std::uint32_t> output) const {
  auto width = static_cast<std::size_t>(divider());
  for (auto dot : dots) {
    auto count = std::min(width, output.size());
    if (count == 0) {
      break;
    }
    std::fill_n(output.data(), count, colour(dot));
    output = output.subspan(count);
  }
}
} // namespace vitrine::devices

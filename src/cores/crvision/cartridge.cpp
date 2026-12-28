// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Fabio Priuli
// Derived from: MAME @ db241df3f0 src/devices/bus/crvision/rom.cpp and src/devices/bus/crvision/slot.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/crvision/cartridge.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::crvision {

void map_cartridge(std::span<const std::uint8_t> image, std::span<std::uint8_t, 32768> window) {
  constexpr std::size_t kPage = 2048;
  constexpr std::size_t kBank = 8 * kPage;
  const auto pages = image.size() / kPage;
  if (image.size() % kPage != 0 || pages < 2 || pages == 7 || (pages > 9 && pages != 16)) {
    throw std::runtime_error("Expected a 4, 6, 8, 10, 12, 16, 18 or 32 KB cartridge.");
  }
  if (pages == 16) {
    std::copy(image.begin(), image.end(), window.begin());
    return;
  }

  // MAME read_rom80: dumps start with the ROM ending at $BFFF. On 16K boards A13 is inverted.
  // read_rom40: the final small chip repeats across $4000-$7FFF on 10K, 12K and 18K boards.
  std::fill(window.begin(), window.end(), std::uint8_t{0xFF});
  const auto extra = pages >= 8 ? 8 * kPage : 4 * kPage;
  for (std::size_t offset = 0; offset < kBank; ++offset) {
    if (image.size() > extra) {
      window[offset] = image[extra + offset % (image.size() - extra)];
    }
    auto& upper = window[kBank + offset];
    if (pages >= 8) {
      upper = image[offset ^ (4 * kPage)];
    } else if (pages >= 4) {
      upper = image[offset % (4 * kPage)];
    } else if ((offset & (2 * kPage)) != 0) {
      upper = image[offset % (2 * kPage)];
    } else if (pages == 3) {
      upper = image[2 * kPage + offset % kPage];
    }
  }
}

} // namespace vitrine::cores::crvision

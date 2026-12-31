// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Derived from: MAME @ db241df3f0 src/mame/thomson/thomson_m.cpp and to_video.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/machine.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::thomson {
namespace {
enum Mode {
  kCompatible = 0,
  kPastel = 0x20,
  kBitmap4 = 0x21,
  kPacked4 = 0x41,
  kHalf4 = 0x59,
  kColumns80 = 0x2a,
  kBitmap16 = 0x7b,
  kInterleaved16 = 0x5b,
  kPage1 = 0x24,
  kPage2 = 0x25,
  kOverlay = 0x26,
  kHalfOverlay = 0x3e,
  kOverlay3 = 0x3f
};
// thom_pal_init, truncating 255 * (level / 15) ^ (1 / 2.8).
constexpr int kLevel[] = {0, 96, 124, 143, 159, 172, 183, 194, 203, 212, 220, 228, 235, 242, 248, 255};
} // namespace

void Machine::palette_update(int index) {
  const int red_green = palette_bytes_[index * 2];
  const int blue = palette_bytes_[index * 2 + 1] & 15;
  // Only the TO9 inverts the palette address line (to9_vreg_w).
  palette_[index ^ (model_ == Model::To9 ? 8 : 0)] =
      0xff000000u | (kLevel[red_green & 15] << 16) | (kLevel[red_green >> 4] << 8) | kLevel[blue];
}

// MAME to_video.cpp UPDATE_HI. A group always occupies sixteen dot clocks.
// The two bytes are fetched together even in the single-plane modes.
int Machine::pixel_colour(int forme, int colour, int pixel) const {
  const int mask = 0x80 >> (pixel / 2);
  const int half = 0x80 >> (pixel / 4);
  const int left = (forme & mask) != 0 ? 1 : 0;
  const int right = (colour & mask) != 0 ? 1 : 0;
  const int packed = pixel < 8 ? forme : colour;
  switch (mode_) {
  case kPastel: // Undocumented MO encoding verified on TO8D in video_mode_w.
    return (left != 0 ? colour >> 4 : colour & 15) ^ 8;
  case kBitmap4:
    return left * 2 + right;
  case kPacked4:
    return (packed >> (6 - (pixel & 6))) & 3;
  case kHalf4:
    return (forme >> (6 - 2 * (pixel / 4))) & 3;
  case kColumns80:
    return (packed & (0x80 >> (pixel & 7))) != 0 ? (model_ == Model::To9 ? 6 : 1) : 0;
  case kBitmap16:
    return (pixel & 4) == 0 ? packed >> 4 : packed & 15;
  case kInterleaved16: {
    // Alternate bitmap 16 interleaves two bits from each plane (tbl_bit16).
    const int shift = 6 - 2 * (pixel / 4);
    const int high = forme >> shift;
    const int low = colour >> shift;
    return ((high & 2) << 2) | ((low & 2) << 1) | ((high & 1) << 1) | (low & 1);
  }
  case kPage1:
    return left;
  case kPage2:
    return right * 2;
  case kOverlay:
    return left != 0 ? 1 : right * 2;
  case kHalfOverlay:
    return (forme & half) != 0 ? 1 : (colour & half) != 0 ? 2 : 0;
  case kOverlay3:
    // UPDATE_HI(overlay3) confirms consecutive colours in nibble priority order.
    return (forme & half) != 0           ? 1
           : (forme & (half >> 4)) != 0  ? 2
           : (colour & half) != 0        ? 3
           : (colour & (half >> 4)) != 0 ? 4
                                         : 0;
  case kCompatible:
  default:
    if (mo()) {
      return left != 0 ? colour >> 4 : colour & 15;
    }
    const int index = left != 0 ? (colour >> 3) & 15 : (colour & 7) | ((colour >> 4) & 8);
    return model_ == Model::To9 ? index : index ^ 8;
  }
}

void Machine::enhanced_video(int line, int group, int index) {
  constexpr int kPlane = 0x2000;
  constexpr int kSyncStart = 2 * (512 - 46), kSyncEnd = 2 * (512 - 6);
  std::array<std::uint32_t, 16> pixels;
  for (int pixel = 0; pixel < 16; ++pixel) {
    const int entry = render_ && index >= 0 ? pixel_colour(ram_[index], ram_[index + kPlane], pixel) : sys2_ & 15;
    pixels[static_cast<std::size_t>(pixel)] = palette_[entry];
  }
  show_group(pixels, group * 16, kSyncStart, kSyncEnd, line < 3);
}

void Machine::show_group(std::span<const std::uint32_t> pixels, int dot, int sync, int sync_end, bool vsync) {
  const int count = static_cast<int>(pixels.size());
  monitor_.video_line(pixels.data(), count, std::clamp(sync - dot, 0, count), std::clamp(sync_end - dot, 0, count), vsync,
                      render_);
}
} // namespace vitrine::cores::thomson

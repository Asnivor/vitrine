// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/n64/n64_header.h"

#include "common/crc32.h"

#include <array>
#include <string_view>

namespace vitrine::devices {

bool N64Header::pal() const {
  constexpr std::string_view kPal = "DFHILPSUWXYZ";
  return pal_boot || kPal.find(country) != std::string_view::npos;
}

N64Header n64_header(std::span<const std::uint8_t> bytes) {
  constexpr std::array<std::uint8_t, 4> kSignature{0x80, 0x37, 0x12, 0x40};
  if (bytes.size() < kSignature.size()) {
    return {};
  }
  for (unsigned mask : {0u, 1u, 3u}) {
    bool matches = true;
    for (std::size_t i = 0; i < kSignature.size(); ++i) {
      matches &= bytes[i ^ mask] == kSignature[i];
    }
    if (matches) {
      N64Header header{static_cast<int>(mask)};
      if (bytes.size() >= 64) {
        header.country = static_cast<char>(bytes[0x3e ^ mask]);
        header.region_free = bytes[0x3c ^ mask] == 'E' && bytes[0x3d ^ mask] == 'D' && (bytes[0x3f ^ mask] & 2);
        // Most PAL and NTSC boards share IPL3. The 7102 is distinctive
        // enough to identify PAL even if the destination code is absent.
        if (bytes.size() >= 4096 && !header.region_free && (header.country == 0 || header.country == 'A')) {
          std::array<std::uint8_t, 4096 - 64> boot{};
          for (std::size_t i = 0; i < boot.size(); ++i) {
            boot[i] = bytes[(i + 64) ^ mask];
          }
          header.pal_boot = crc32(boot) == 0x009e9ea3;
        }
      }
      return header;
    }
  }
  return {};
}

} // namespace vitrine::devices

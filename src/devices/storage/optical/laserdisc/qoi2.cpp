// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa thirdparty/qon/qoi2.h, Copyright (c) 2025 Roger Sanders, based on QOI,
// Copyright (c) 2021 Dominic Szablewski

#include "devices/storage/optical/laserdisc/qoi2.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace vitrine::devices::optical {
namespace {

struct Dot {
  std::uint8_t red = 0, green = 0, blue = 0, alpha = 0;
  [[nodiscard]] std::size_t place() const { return (red * 3U + green * 5U + blue * 7U + alpha * 11U) & 63U; }
};

std::uint8_t sum(std::uint8_t part, int change) { return static_cast<std::uint8_t>(part + change); }

} // namespace

bool unpack_qoi2(std::span<const std::uint8_t> packed, std::span<std::uint8_t> out) {
  constexpr std::size_t kChannels = 3;
  constexpr std::uint8_t kWithAlpha = 0x6A;
  constexpr std::uint8_t kLiterals = 0xFC;
  constexpr std::uint8_t kLongRun = 0xE0;
  constexpr std::uint8_t kRun = 0xC0;
  constexpr std::uint8_t kGreenFirst = 0x80;
  constexpr std::uint8_t kSmallChange = 0x40;

  std::array<Dot, 64> seen{};
  Dot dot{0, 0, 0, 255};
  std::uint8_t* to = out.data();
  std::uint8_t* const end = to + out.size() / kChannels * kChannels;
  std::size_t at = 0;
  const auto put = [&to, &dot] {
    to[0] = dot.red;
    to[1] = dot.green;
    to[2] = dot.blue;
    to += kChannels;
  };
  while (to != end) {
    if (at >= packed.size()) {
      return false;
    }
    const std::uint8_t code = packed[at++];
    const std::size_t left = packed.size() - at;
    if (code >= kLiterals) {
      const std::size_t dots = std::min<std::size_t>((code & 3U) + 1U, static_cast<std::size_t>(end - to) / kChannels);
      if (left < dots * kChannels) {
        return false;
      }
      for (std::size_t count = 0; count < dots; ++count, at += kChannels) {
        dot.red = packed[at];
        dot.green = packed[at + 1];
        dot.blue = packed[at + 2];
        seen[dot.place()] = dot;
        put();
      }
      continue;
    }
    if (code >= kRun) {
      const std::size_t length = code >= kLongRun ? ((code & 0x1FU) + 2U) * 32U : (code & 0x1FU) + 1U;
      seen[dot.place()] = dot;
      for (std::size_t count = 0; count < length && to != end; ++count) {
        put();
      }
      continue;
    }
    if (code == kWithAlpha) {
      if (left < 4) {
        return false;
      }
      dot = {packed[at], packed[at + 1], packed[at + 2], packed[at + 3]};
      at += 4;
    } else if (code >= kGreenFirst) {
      if (left < 1) {
        return false;
      }
      const int green = (code & 0x3F) - 32;
      const int others = packed[at++];
      dot.red = sum(dot.red, green - 8 + (others >> 4));
      dot.green = sum(dot.green, green);
      dot.blue = sum(dot.blue, green - 8 + (others & 15));
    } else if (code >= kSmallChange) {
      dot.red = sum(dot.red, (code >> 4 & 3) - 2);
      dot.green = sum(dot.green, (code >> 2 & 3) - 2);
      dot.blue = sum(dot.blue, (code & 3) - 2);
    } else {
      dot = seen[code];
    }
    seen[dot.place()] = dot;
    put();
  }
  return true;
}

} // namespace vitrine::devices::optical

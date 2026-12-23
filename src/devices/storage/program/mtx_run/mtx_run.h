// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace vitrine::devices {

// A Memotech MTX's .run: the address it goes to and starts at, its length and the bytes.
struct MtxRun {
  std::uint16_t base = 0;
  std::span<const std::uint8_t> data;
};
// Throws std::runtime_error.
[[nodiscard]] inline MtxRun read_mtx_run(std::span<const std::uint8_t> image) {
  if (image.size() < 4) {
    throw std::runtime_error("Not an MTX .RUN file: shorter than its header");
  }
  const int base = image[0] | (image[1] << 8), length = image[2] | (image[3] << 8);
  if (base < 0x4000 || base + length > 0x10000 || image.size() < static_cast<std::size_t>(length) + 4) {
    throw std::runtime_error("Not an MTX .RUN file: its header gives " + std::to_string(length) + " bytes at " +
                             std::to_string(base));
  }
  return {static_cast<std::uint16_t>(base), image.subspan(4, static_cast<std::size_t>(length))};
}

} // namespace vitrine::devices

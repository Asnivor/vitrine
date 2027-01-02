// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::devices {

// The cartridge's domain timings form a signature in the first word.
// A copier may reverse byte pairs or complete words (N64brew ROM Header).
struct N64Header {
  int byte_mask = -1;
  char country = 0;
  bool region_free = false;
  bool pal_boot = false;

  [[nodiscard]] bool valid() const { return byte_mask >= 0; }
  [[nodiscard]] bool pal() const;
};

[[nodiscard]] N64Header n64_header(std::span<const std::uint8_t> bytes);

} // namespace vitrine::devices

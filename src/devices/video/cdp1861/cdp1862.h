// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/cdp1861/cdp1861.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// The CDP1862 colour generator, which stands beside a CDP1861 and turns three bits per byte of picture into its colour;
// the CDP1864 has the same part inside. Until the colour memory is first written (the CON pin) every dot is white. The
// background is one of four darker colours, stepped through by a pulse: blue, black, green, red.
//
// Source: RCA's CDP1862 and CDP1864 datasheets, and RCA's CHIP-8X manual for the order of the backgrounds. (MAME steps
// the CDP1862's as blue, black, red, green, and the CDP1864's as here.)
class Cdp1862 {
public:
  void reset() {
    background_ = 0;
    enabled_ = false;
  }
  void enable_colour() { enabled_ = true; }
  void step_background() { background_ = static_cast<std::uint8_t>((background_ + 1) % kBackgrounds.size()); }

  [[nodiscard]] std::uint8_t background() const { return kBackgrounds[background_]; }
  [[nodiscard]] std::uint8_t dot(bool red, bool green, bool blue) const {
    if (!enabled_) {
      return Cdp1861::kWhite;
    }
    return static_cast<std::uint8_t>((red ? 4 : 0) | (green ? 2 : 0) | (blue ? 1 : 0));
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("CDP1862", 1, [&] {
      archive.sync("background", background_);
      archive.sync("enabled", enabled_);
      background_ = static_cast<std::uint8_t>(background_ % kBackgrounds.size());
    });
  }

private:
  // The background's resistor lets through about half of what a dot's do.
  static constexpr std::array<std::uint8_t, 4> kBackgrounds = {Cdp1861::kDark | 1, Cdp1861::kDark, Cdp1861::kDark | 2,
                                                               Cdp1861::kDark | 4};

  std::uint8_t background_ = 0;
  bool enabled_ = false;
};

} // namespace vitrine::devices

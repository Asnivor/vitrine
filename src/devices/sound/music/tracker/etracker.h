// SPDX-License-Identifier: LGPL-3.0-only AND GPL-3.0-or-later
// Copyright (c) Vitamin/CAIG (ZXTune)
// Derived from: ZXTune @ 427aaa958b src/formats/chiptune/saa/etracker.cpp, src/module/players/saa/etracker.cpp,
//               saa_base.cpp (https://github.com/vitamin-caig/zxtune, LGPL-3.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/sound/music/tracker/tracker.h"

#include <memory>
#include <span>
#include <string>

namespace vitrine::devices::ay {

// E-Tracker v1.x modules (ESI's tracker, the SAM Coupé's commonest): six SAA 1099 channels, known by
// "ETracker (C) BY ESI." at offset 10, whatever the file is called. nullptr with `error` if not one.
[[nodiscard]] std::shared_ptr<const TrackerModule> parse_etracker(std::span<const std::uint8_t> bytes,
                                                                  std::string* error = nullptr);
[[nodiscard]] bool looks_like_etracker(std::span<const std::uint8_t> bytes);

} // namespace vitrine::devices::ay

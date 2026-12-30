// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <string>

namespace vitrine::devices::optical {
class CdImage;
}

namespace vitrine::cores::psx {

// What a disc says it is.
struct DiscId {
  std::string serial; // "SLES-02965", from the program's name in SYSTEM.CNF; empty if it names none
  std::string date;   // "20000810", when the volume was made: two pressings of a game can share a serial
};
[[nodiscard]] DiscId disc_id(const devices::optical::CdImage& disc);

} // namespace vitrine::cores::psx

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::advantage {

inline constexpr int kKeys = 88; // the manual's numbers, from 1

// What a key sends: alone, with Shift, with Control, with both and with Cmnd.
struct KeyCodes {
  static constexpr std::uint8_t kAsWithout = 0; // Cmnd makes no difference
  enum Lock : std::uint8_t { kNoLock, kCapsLock, kCursorLock };

  std::array<std::uint8_t, 4> codes{};
  std::uint8_t command = kAsWithout;
  Lock lock = kNoLock; // the light that makes it send what Shift would
  bool sends = false;
};

// The keys that send nothing by themselves.
inline constexpr int kCommandKey = 36, kControlKey = 37, kAllCapsKey = 53, kLeftShiftKey = 54, kRightShiftKey = 65,
                     kCursorLockKey = 87, kDeleteKey = 15;

[[nodiscard]] const std::array<KeyCodes, kKeys>& key_codes();
// Each key is on the line of its number's eighth.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::advantage

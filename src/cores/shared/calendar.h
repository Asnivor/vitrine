// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A date and time that counts emulated seconds, for the clock chips and processors that keep one.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace vitrine::cores {

struct Calendar {
  std::uint16_t year = 1980;
  std::uint8_t month = 1;
  std::uint8_t day = 1;
  std::uint8_t hour = 0;
  std::uint8_t minute = 0;
  std::uint8_t second = 0;
  std::uint8_t weekday = 0; // 0 for Sunday; it only counts on, as a clock's does that is set to a wrong one

  // From "YYYY-MM-DD HH:MM:SS", from 1980 to 2079. Nothing if that isn't a date.
  [[nodiscard]] static std::optional<Calendar> from_text(std::string_view text);

  // A second later. True if that is a new minute.
  bool count_second();

  void sync_state(emu::StateArchive& archive);
};

} // namespace vitrine::cores

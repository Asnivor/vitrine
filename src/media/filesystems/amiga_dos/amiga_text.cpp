// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/amiga_dos/amiga_text.h"

#include <chrono>
#include <format>
#include <string_view>

namespace vitrine::media {

std::string amiga_text(std::span<const std::uint8_t> text) {
  std::string out;
  for (const std::uint8_t c : text) {
    if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
      out += std::format("{{{:02X}}}", c);
    } else if (c < 0x80) {
      out += static_cast<char>(c);
    } else {
      out += static_cast<char>(0xC0 | c >> 6);
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

std::string amiga_protection(std::uint32_t bits) {
  // the first four are set to say so, the rest to forbid
  std::string s;
  static constexpr std::string_view kLetters = "hsparwed";
  for (std::size_t i = 0; i < 8; ++i) {
    const bool set = (bits >> (7 - i) & 1) != 0;
    s += set == (i < 4) ? kLetters[i] : '-';
  }
  return s == "----rwed" ? std::string() : s;
}

std::string amiga_date(std::uint32_t days, std::uint32_t minutes, std::uint32_t ticks) {
  if (days == 0 || days > 60000 || minutes >= 1440 || ticks >= 3000) {
    return {};
  }
  const std::chrono::year_month_day d{std::chrono::sys_days{std::chrono::January / 1 / 1978} + std::chrono::days{days}};
  return std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", static_cast<int>(d.year()),
                     static_cast<unsigned>(d.month()), static_cast<unsigned>(d.day()), minutes / 60, minutes % 60,
                     ticks / 50);
}

} // namespace vitrine::media

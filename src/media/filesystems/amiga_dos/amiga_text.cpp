// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/amiga_dos/amiga_text.h"

#include <chrono>
#include <format>
#include <optional>
#include <stdexcept>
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

std::array<std::uint32_t, 3> amiga_time(std::string_view date) {
  const auto n = [&](std::size_t at, std::size_t count) {
    int v = 0;
    for (const char c : date.substr(at, count)) {
      v = v * 10 + (c >= '0' && c <= '9' ? c - '0' : 0);
    }
    return v;
  };
  if (date.size() < 19 || n(0, 4) < 1978) {
    return {};
  }
  const std::chrono::sys_days day{std::chrono::year{n(0, 4)} / n(5, 2) / n(8, 2)};
  const auto days = (day - std::chrono::sys_days{std::chrono::January / 1 / 1978}).count();
  return {static_cast<std::uint32_t>(days), static_cast<std::uint32_t>(n(11, 2) * 60 + n(14, 2)),
          static_cast<std::uint32_t>(n(17, 2) * 50)};
}

} // namespace vitrine::media

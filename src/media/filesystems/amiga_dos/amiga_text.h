// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::media {

// What the Amiga's filing systems have in common, made readable.

// Latin-1 text as UTF-8; anything that doesn't print as its number, "{1B}".
[[nodiscard]] std::string amiga_text(std::span<const std::uint8_t> text);
// Protection bits as the Amiga's List shows them, "--p-rwed"; empty for the usual "----rwed".
[[nodiscard]] std::string amiga_protection(std::uint32_t bits);
// Days since 1978, minutes and fiftieths of a second: "1991-08-23 04:11:47". Empty if they make no date.
[[nodiscard]] std::string amiga_date(std::uint32_t days, std::uint32_t minutes, std::uint32_t ticks);
// The other way, from "1987-03-01 12:00:00": days since 1978, minutes, fiftieths; zeros for anything else.
[[nodiscard]] std::array<std::uint32_t, 3> amiga_time(std::string_view date);

} // namespace vitrine::media

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace vitrine::media {

// What the Amiga's filing systems have in common, made readable.

// Latin-1 text as UTF-8; anything that doesn't print as its number, "{1B}".
[[nodiscard]] std::string amiga_text(std::span<const std::uint8_t> text);
// Protection bits as the Amiga's List shows them, "--p-rwed"; empty for the usual "----rwed".
[[nodiscard]] std::string amiga_protection(std::uint32_t bits);
// Days since 1978, minutes and fiftieths of a second: "1991-08-23 04:11:47". Empty if they make no date.
[[nodiscard]] std::string amiga_date(std::uint32_t days, std::uint32_t minutes, std::uint32_t ticks);

} // namespace vitrine::media

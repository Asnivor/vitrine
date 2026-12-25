// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace vitrine::cores::m100 {

// A program in the tokens of the PC-8201's N82-BASIC as LIST would print it; `rom` has the words. Nothing for a file
// that isn't one.
[[nodiscard]] std::optional<std::string> list_nec_program(std::span<const std::uint8_t> file,
                                                          std::span<const std::uint8_t> rom);

} // namespace vitrine::cores::m100

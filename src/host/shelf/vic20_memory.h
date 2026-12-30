// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::host {

// The memory that a VIC-20 needs for a program, by where it was saved from. BASIC starts at &1001 on the machine as it
// was sold, at &0401 with 3K more, and at &1201 with 8K or more; machine code is where it is put.
enum class Vic20Memory : std::uint8_t { None, Three, Eight, All };

// By what an image holds: a program (.prg), a tape's headers (.tap) or a disk's first program. None if it can't tell.
[[nodiscard]] Vic20Memory vic20_memory(std::span<const std::uint8_t> data, std::string_view name);

// By the names of collections: "[8k]".
[[nodiscard]] Vic20Memory vic20_memory_by_name(std::string_view lower_case_name);

} // namespace vitrine::host

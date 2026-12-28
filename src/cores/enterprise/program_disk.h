// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::enterprise {

// Whether a file is a program that EXOS or IS-BASIC loads: a header of 16 bytes, with 0, the kind (4 a BASIC program, 5
// machine code) and its length.
[[nodiscard]] bool is_program(std::span<const std::uint8_t> start);

// A disk of a program and the files that came with it, which is how most of the Enterprise's software is kept today.
// The program is on it twice, by its own name and as START, which the START key (F1) loads and runs. Nothing when none
// of the files is a program, when one is a disk or a tape, or when they don't fit.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> disk_of_programs(std::span<const emu::NamedFile> files);

} // namespace vitrine::cores::enterprise

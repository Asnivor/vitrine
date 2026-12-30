// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Files of what is in an Exelmemoire, Exelvision's cartridge of battery-backed memory at 8000: `.cram`, a program that lies
// there or the whole memory, and `.bkp`, a copy of 16K that ExelDOS's CRAMDISK made (README.md).
inline constexpr std::size_t kExelmemoireVolume = 16384;

// The memory from 8000 on. An image that is neither comes back as it is.
[[nodiscard]] std::vector<std::uint8_t> exelmemoire_contents(std::span<const std::uint8_t> file);

// Whether only BASIC can start the program, by CALL EXEC(32768): one without the mark that the machine looks for.
[[nodiscard]] bool exelmemoire_wants_basic(std::span<const std::uint8_t> file);

} // namespace vitrine::devices

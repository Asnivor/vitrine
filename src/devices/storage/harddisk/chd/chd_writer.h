// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::devices {

// A hard disk written as a CHD of version 5 (README.md), a hunk at a time.
struct ChdSource {
  std::uint64_t size = 0; // rounded up to whole sectors of 512 bytes, with zeros
  std::function<void(std::uint64_t offset, std::span<std::uint8_t> out)> read; // throws if it can't
};

// The heads and sectors that a disk of this size could have, as the file's metadata says it: "CYLS:4,HEADS:4,SECS:32,BPS:512".
[[nodiscard]] std::string chd_geometry(std::uint64_t size);

// `compressed` with zlib, or as it is, which is what MAME can write to. Throws std::runtime_error, for the user, if the
// disk is too large or `out`, which must be able to go back to its start, fails.
void write_chd(std::ostream& out, const ChdSource& disk, std::string_view geometry, bool compressed);

} // namespace vitrine::devices

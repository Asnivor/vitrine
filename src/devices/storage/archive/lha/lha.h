// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A file or a folder in an archive.
struct LhaEntry {
  std::string path; // '/' between folders, in the archive's own bytes; never leaves the archive's top
  std::vector<std::uint8_t> data;
  bool directory = false; // a folder (kept even when empty: a game may save into it)
  bool cut_short = false; // it says it is longer than what came out
  bool bad_sum = false;   // all of it came out, but it isn't what was packed
  std::string date;       // "1992-03-04 12:00:00", or empty
};

// An LHA archive (the method at bytes 2 to 6, "-lh5-" and the like).
[[nodiscard]] bool is_lha(std::span<const std::uint8_t> data);

// Everything in it that comes out, in its order; empty if nothing does.
[[nodiscard]] std::vector<LhaEntry> read_lha(std::span<const std::uint8_t> data);

// '/' between folders, no leading "./" or '/', no "." or ".." parts; empty if nothing is left.
[[nodiscard]] std::string archive_path(std::string_view raw);

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

// What two disks, or two files, have in common and where they differ.
namespace vitrine::media {

struct BytesCompared {
  std::uint64_t first_size = 0, second_size = 0;
  std::uint64_t different = 0; // bytes, of those that both have
  std::vector<Range> ranges;   // where; places a few bytes apart are one range
  bool more = false;           // there are more ranges than were asked for
  [[nodiscard]] bool same() const { return different == 0 && first_size == second_size; }
};
[[nodiscard]] BytesCompared compare_bytes(const Source& first, const Source& second, std::size_t most_ranges = 1000,
                                          const std::atomic<bool>* stop = nullptr);

struct FileCompared {
  enum class Result : std::uint8_t { Same, Different, FirstOnly, SecondOnly };
  std::string path;
  bool folder = false;
  Result result = Result::Same;
  std::string about; // "1,024 bytes, and 980", "12 bytes differ, from &40", "another date"
};
// Every file and folder of both, by path in any case: those that differ first, then the others.
[[nodiscard]] std::vector<FileCompared> compare_files(const FilingSystem& first, const FilingSystem& second,
                                                      const std::atomic<bool>* stop = nullptr);

} // namespace vitrine::media

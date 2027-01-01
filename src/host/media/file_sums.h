// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/checksums.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::host {

// A file's checksums, to find it by in a list of ROMs, disks, tapes or CDs.
struct FileSums {
  std::string name;
  std::uint64_t size = 0;
  Checksums sums;
};

// Those of the file at `path`, in parts, as it may be a whole CD. In an archive each file has its own, or only the one
// that `path` names ("x.zip|disk1.dsk"); a .cue has its tracks' files after it. `tell` hears how many bytes are done of
// how many, and stops the work when it returns false; the result is then empty. Throws std::runtime_error, for the user, if a file
// can't be read.
[[nodiscard]] std::vector<FileSums>
file_sums(std::string_view path, const std::function<bool(std::uint64_t done, std::uint64_t all)>& tell = {});

// "CRC32", "MD5", "SHA-1" and "SHA-256" with each one.
[[nodiscard]] std::vector<std::pair<std::string, std::string>> named_sums(const Checksums& sums);

} // namespace vitrine::host

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/convert/convert.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Every image in a folder, and in those within it, extracted, converted or checked in one go (docs/media-library.md).
// Nothing in the folder changes, and nothing that exists is written over: what is there already is passed over, so a
// job that was stopped goes on where it was.

namespace vitrine::host {

struct FolderJob {
  enum class Work : std::uint8_t { Extract, Convert, Check };
  Work work = Work::Check;
  std::filesystem::path from;
  std::filesystem::path to;              // the results' folder, laid out as `from` is; a check has none
  const media::Target* format = nullptr; // to convert to
  bool allow_loss = false;               // convert what the format can't hold all of too
};

struct FolderLine {
  enum class Result : std::uint8_t {
    Done,
    Partly, // with something lost, damaged or wrong
    Skipped,
    Failed,
  };
  std::string file; // its path from the folder on
  Result result = Result::Done;
  std::string about;                // "12 files", or why not
  std::vector<std::string> details; // what is wrong or lost, a line each
};

struct FolderReport {
  std::vector<FolderLine> lines;
  bool stopped = false;
  std::filesystem::path written; // the report's own file, beside the results; empty: there is none

  [[nodiscard]] std::size_t count(FolderLine::Result result) const;
  [[nodiscard]] std::string summary() const; // "40 done, 2 partly, 1 passed over, 0 failed"
  [[nodiscard]] std::string text() const;    // all of it, for a file
};

// `progress` is told of each file before it is opened, with how many went before and how many there are; false stops.
// Throws std::runtime_error only if the folders themselves can't be used.
[[nodiscard]] FolderReport
run_folder_job(const FolderJob& job,
               const std::function<bool(const std::string& file, std::size_t done, std::size_t all)>& progress);

} // namespace vitrine::host

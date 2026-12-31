// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/state/save_ram_file.h"

#include "host/state/savestate_file.h"

#include <algorithm>
#include <ctime>
#include <format>
#include <string>
#include <system_error>

namespace vitrine::host {
namespace fs = std::filesystem;
namespace {

constexpr std::chrono::seconds kLongest{30}; // for a memory that never stays the same, as one with a clock in it

// "20261231-154512", in UTC, by which they sort.
std::string stamp() {
  const std::time_t now = std::time(nullptr);
  std::tm utc{};
#ifdef _WIN32
  gmtime_s(&utc, &now);
#else
  gmtime_r(&now, &utc);
#endif
  return std::format("{:04}{:02}{:02}-{:02}{:02}{:02}", utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour,
                     utc.tm_min, utc.tm_sec);
}

} // namespace

std::optional<SaveRamFile::Bytes> SaveRamFile::read() {
  std::error_code ec;
  if (!fs::exists(path_, ec)) {
    return std::nullopt;
  }
  const auto bytes = read_file(path_);
  const auto* first = reinterpret_cast<const std::uint8_t*>(bytes.data());
  written_.emplace(first, first + bytes.size());
  return written_;
}

void SaveRamFile::keep(std::span<const std::uint8_t> memory, bool now, Clock::time_point time) {
  if (!written_) {
    (void)read();
  }
  if (written_ && std::ranges::equal(memory, *written_)) {
    changed_.reset();
    went_back_ = went_back_ && now; // it played on with what the file holds: that was no step back
    return;
  }
  const bool settled = changed_ && std::ranges::equal(memory, seen_);
  if (!changed_) {
    changed_ = time;
  }
  if (!now && !settled && time - *changed_ < kLongest) {
    seen_.assign(memory.begin(), memory.end());
    return;
  }
  if (went_back_ && written_) {
    copy_to_older(path_);
  }
  std::error_code ec;
  fs::create_directories(path_.parent_path(), ec);
  replace_file(path_, std::as_bytes(memory));
  written_.emplace(memory.begin(), memory.end());
  changed_.reset();
  went_back_ = false;
}

void copy_to_older(const fs::path& path) {
  const auto folder = path.parent_path() / "older";
  fs::create_directories(folder);
  const auto begins = path.stem().u8string() + u8" ";
  const auto name = [&](int again) {
    const auto when = std::format("{}-{:02}", stamp(), again); // several in one second, in order
    return folder / (begins + std::u8string(when.begin(), when.end()) + path.extension().u8string());
  };
  int again = 0;
  while (fs::exists(name(again))) {
    ++again;
  }
  fs::copy_file(path, name(again));
  std::vector<fs::path> copies;
  for (const auto& entry : fs::directory_iterator(folder)) {
    if (entry.path().filename().u8string().starts_with(begins)) {
      copies.push_back(entry.path());
    }
  }
  std::ranges::sort(copies);
  std::error_code ec;
  for (std::size_t i = 0; i + SaveRamFile::kCopies < copies.size(); ++i) {
    fs::remove(copies[i], ec);
  }
}

} // namespace vitrine::host

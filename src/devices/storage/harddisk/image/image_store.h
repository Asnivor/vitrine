// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <span>
#include <vector>

namespace vitrine::devices {

// A large image's bytes, in memory or read from its file as they are needed, and the 4 KB pages that the machine has
// written, which are what a state holds. The file itself is never written: the host does that (emu::MediaBay's
// file_parts()).
class ImageStore {
public:
  static constexpr std::size_t kPage = 4096;

  explicit ImageStore(std::vector<std::uint8_t> image);
  // Throws std::runtime_error if the file can't be read.
  explicit ImageStore(const std::filesystem::path& path);

  [[nodiscard]] std::uint64_t size() const { return size_; }
  [[nodiscard]] bool from_file() const { return file_.is_open(); }

  // Zeros past the end.
  void read(std::uint64_t offset, std::span<std::uint8_t> data);
  // Only within the image: the callers see to it.
  void write(std::uint64_t offset, std::span<const std::uint8_t> bytes);

  [[nodiscard]] std::uint64_t writes() const { return writes_; } // goes up with each, and when a state is loaded
  [[nodiscard]] bool has_writes() const { return !pages_.empty(); }
  // The whole image as it is now; only of one in memory.
  [[nodiscard]] std::vector<std::uint8_t> contents() const;
  void each_written(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& take) const;
  void sync_writes(emu::StateArchive& archive);

private:
  using Page = std::array<std::uint8_t, kPage>;

  void read_original(std::uint64_t offset, std::span<std::uint8_t> data);

  std::vector<std::uint8_t> image_;
  std::ifstream file_;
  std::uint64_t size_ = 0;
  std::map<std::uint64_t, Page> pages_;
  std::uint64_t writes_ = 0;
};

} // namespace vitrine::devices

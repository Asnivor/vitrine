// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// A drive's shape as its controller sees it.
struct DiskShape {
  int cylinders = 0;
  int heads = 0;
  int sectors = 0;
  friend bool operator==(const DiskShape&, const DiskShape&) = default;
};

// A hard disk of 512-byte sectors: a plain image, a CHD (MAME's compressed format), or a plain image too large for
// memory, read from its file as the machine uses it. Neither is ever changed: what the machine writes is kept beside
// it, in memory, and is what a state holds.
class DiskImage {
public:
  static constexpr std::size_t kSectorBytes = 512;
  using Sector = std::array<std::uint8_t, kSectorBytes>;

  // Throw std::runtime_error, with a reason for the user, if it can't be used.
  [[nodiscard]] static std::shared_ptr<DiskImage> open(std::vector<std::uint8_t> bytes);
  [[nodiscard]] static std::shared_ptr<DiskImage> open_file(const std::filesystem::path& path);

  DiskImage(const DiskImage&) = delete;
  DiskImage& operator=(const DiskImage&) = delete;
  ~DiskImage();

  [[nodiscard]] std::uint64_t sectors() const { return sectors_; }
  // A CHD's own, what the partition table of a plain image goes by, or a guess from the size.
  [[nodiscard]] DiskShape shape() const { return shape_; }

  // False past the end.
  bool read(std::uint64_t sector, std::span<std::uint8_t, kSectorBytes> data) const;
  bool write(std::uint64_t sector, std::span<const std::uint8_t, kSectorBytes> data);

  [[nodiscard]] bool file_backed() const;
  [[nodiscard]] bool has_writes() const { return !writes_.empty(); }
  [[nodiscard]] std::uint64_t changes() const { return changes_; }
  void for_each_write(const std::function<void(std::uint64_t sector, std::span<const std::uint8_t>)>& use) const;
  // The whole disk as it now is, as a plain image.
  [[nodiscard]] std::vector<std::uint8_t> contents() const;

  void sync_writes(emu::StateArchive& archive);

private:
  struct Source;
  explicit DiskImage(std::unique_ptr<Source> source);
  bool read_original(std::uint64_t sector, std::span<std::uint8_t, kSectorBytes> data) const;
  [[nodiscard]] DiskShape find_shape() const;

  std::unique_ptr<Source> source_;
  std::uint64_t sectors_ = 0;
  DiskShape shape_;
  std::map<std::uint64_t, Sector> writes_;
  std::uint64_t changes_ = 0;
};

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/scsi/disk/scsi_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <span>
#include <vector>

namespace vitrine::cores::fmtowns {

// A SCSI hard disk's image, plain 512-byte blocks in memory or read from its file as the machine uses it, and the 4 KB
// pages that the machine has written, which are what a state holds.
class HardDiskImage final : public devices::ScsiMedium {
public:
  static constexpr std::size_t kPage = 4096;

  // Both throw std::runtime_error.
  explicit HardDiskImage(std::vector<std::uint8_t> image);
  explicit HardDiskImage(const std::filesystem::path& path);

  [[nodiscard]] std::uint32_t blocks() const override { return static_cast<std::uint32_t>(size_ / kBlock); }
  void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override;
  void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) override;

  [[nodiscard]] bool from_file() const { return file_.is_open(); }
  [[nodiscard]] std::uint64_t writes() const { return writes_; }
  [[nodiscard]] bool has_writes() const { return !pages_.empty(); }
  // The whole image as it is now; only of one in memory.
  [[nodiscard]] std::vector<std::uint8_t> contents() const;
  void each_written(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& take) const;
  void put_back(std::uint64_t offset, std::span<const std::uint8_t> bytes);

  void sync_writes(emu::StateArchive& archive);

private:
  using Page = std::array<std::uint8_t, kPage>;

  void check_size() const;
  void read_original(std::uint64_t offset, std::span<std::uint8_t> data);

  std::vector<std::uint8_t> image_;
  std::ifstream file_;
  std::uint64_t size_ = 0;
  std::map<std::uint64_t, Page> pages_;
  std::uint64_t writes_ = 0;
};

} // namespace vitrine::cores::fmtowns

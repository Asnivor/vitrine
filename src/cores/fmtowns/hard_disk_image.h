// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/harddisk/image/image_store.h"
#include "devices/storage/scsi/disk/scsi_disk.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace vitrine::cores::fmtowns {

// A SCSI hard disk's image, plain 512-byte blocks.
class HardDiskImage final : public devices::ScsiMedium {
public:
  // Both throw std::runtime_error.
  explicit HardDiskImage(std::vector<std::uint8_t> image);
  explicit HardDiskImage(const std::filesystem::path& path);

  [[nodiscard]] std::uint32_t blocks() const override { return static_cast<std::uint32_t>(store_.size() / kBlock); }
  void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override;
  void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) override;

  [[nodiscard]] devices::ImageStore& store() { return store_; }
  [[nodiscard]] const devices::ImageStore& store() const { return store_; }

private:
  void check_size() const;

  devices::ImageStore store_;
};

} // namespace vitrine::cores::fmtowns

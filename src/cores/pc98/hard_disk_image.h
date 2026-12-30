// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5 fdd/sxsihdd.c (the images' headers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/harddisk/image/image_store.h"
#include "devices/storage/ide/ide_channel.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::pc98 {

// A hard disk image. HDI (Anex86), NHD (T98-Next), HDD (Virtual98), THD (T98) and SLH (SL9821) say
// what shape they are; anything else is sectors alone, whose size tells.
class HardDiskImage final : public devices::IdeDisk {
public:
  // Both throw std::runtime_error. `extension` is in lower case.
  HardDiskImage(std::vector<std::uint8_t> image, std::string_view extension);
  HardDiskImage(const std::filesystem::path& path, std::string_view extension);

  [[nodiscard]] int cylinders() const override { return cylinders_; }
  [[nodiscard]] int heads() const override { return heads_; }
  [[nodiscard]] int sectors() const override { return sectors_; }
  [[nodiscard]] int sector_bytes() const { return sector_bytes_; }
  [[nodiscard]] std::uint32_t blocks() const { return static_cast<std::uint32_t>(cylinders_ * heads_ * sectors_); }
  // Which of the seven drives that the SASI board knows it is, or -1.
  [[nodiscard]] int sasi_type() const;

  // Sectors of its own size. Nothing is past the end: the callers keep within blocks().
  void read_block(std::uint32_t block, std::span<std::uint8_t> data);
  void write_block(std::uint32_t block, std::span<const std::uint8_t> data);
  void read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) override { read_block(block, data); }
  void write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) override {
    write_block(block, data);
  }

  // The bytes of the whole image, its header among them.
  [[nodiscard]] devices::ImageStore& store() { return store_; }
  [[nodiscard]] const devices::ImageStore& store() const { return store_; }

private:
  void read_header(std::string_view extension);
  [[nodiscard]] std::uint64_t offset(std::uint32_t block) const {
    return data_start_ + std::uint64_t{block} * static_cast<std::uint64_t>(sector_bytes_);
  }

  devices::ImageStore store_;
  std::uint64_t data_start_ = 0;
  int cylinders_ = 0;
  int heads_ = 0;
  int sectors_ = 0;
  int sector_bytes_ = 0;
};

} // namespace vitrine::cores::pc98

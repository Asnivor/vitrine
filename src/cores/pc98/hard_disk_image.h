// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai fdd/sxsihdd.c (the images' headers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/ide/ide_channel.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::pc98 {

// A hard disk image, in memory or read from its file as the machine uses it, and the 4 KB pages that the machine has
// written, which are what a state holds. HDI (Anex86), NHD (T98-Next), HDD (Virtual98), THD (T98) and SLH (SL9821) say
// what shape they are; anything else is sectors alone, whose size tells.
class HardDiskImage final : public devices::IdeDisk {
public:
  static constexpr std::size_t kPage = 4096;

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

  [[nodiscard]] bool from_file() const { return !path_.empty(); }
  [[nodiscard]] std::uint64_t writes() const { return writes_; }
  [[nodiscard]] bool has_writes() const { return !pages_.empty(); }
  // The whole image as it is now; only of one in memory.
  [[nodiscard]] std::vector<std::uint8_t> contents() const;
  void each_written(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& take) const;
  void put_back(std::uint64_t offset, std::span<const std::uint8_t> bytes);

  void sync_writes(emu::StateArchive& archive);

private:
  using Page = std::array<std::uint8_t, kPage>;

  void read_header(std::span<const std::uint8_t> head, std::string_view extension);
  void read_original(std::uint64_t offset, std::span<std::uint8_t> data);
  Page& written_page(std::uint64_t number);

  std::vector<std::uint8_t> image_;
  std::filesystem::path path_;
  std::ifstream file_;
  std::uint64_t size_ = 0;
  std::uint64_t data_start_ = 0;
  int cylinders_ = 0;
  int heads_ = 0;
  int sectors_ = 0;
  int sector_bytes_ = 0;
  std::map<std::uint64_t, Page> pages_;
  std::uint64_t writes_ = 0;
};

} // namespace vitrine::cores::pc98

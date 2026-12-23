// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/scsi/disk/scsi_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace vitrine::devices {

// A hard disk image: the file as it was, and the 256-byte pieces the machine has written, which are what a state holds.
class HardDiskImage final : public ScsiMedium {
public:
  static constexpr std::size_t kPiece = 256;

  explicit HardDiskImage(std::vector<std::uint8_t> image) : image_(std::move(image)) {}

  [[nodiscard]] std::size_t size() const { return image_.size(); }
  // False past the end.
  bool read(std::size_t piece, std::span<std::uint8_t, kPiece> data) const;
  bool write(std::size_t piece, std::span<const std::uint8_t, kPiece> data);
  // As a SCSI disk's blocks, two pieces each.
  [[nodiscard]] std::uint32_t blocks() const override { return static_cast<std::uint32_t>(image_.size() / kBlock); }
  void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override;
  void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) override;
  [[nodiscard]] bool has_writes() const { return !writes_.empty(); }
  [[nodiscard]] std::vector<std::uint8_t> contents() const;
  void sync_writes(emu::StateArchive& archive);

private:
  std::vector<std::uint8_t> image_;
  std::map<std::uint32_t, std::array<std::uint8_t, kPiece>> writes_;
};

} // namespace vitrine::devices

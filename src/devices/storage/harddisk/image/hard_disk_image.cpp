// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/harddisk/image/hard_disk_image.h"

#include <algorithm>

namespace vitrine::devices {

bool HardDiskImage::read(std::size_t piece, std::span<std::uint8_t, kPiece> data) const {
  if ((piece + 1) * kPiece > image_.size()) {
    return false;
  }
  if (const auto found = writes_.find(static_cast<std::uint32_t>(piece)); found != writes_.end()) {
    std::copy(found->second.begin(), found->second.end(), data.begin());
  } else {
    std::copy_n(image_.begin() + static_cast<std::ptrdiff_t>(piece * kPiece), kPiece, data.begin());
  }
  return true;
}

bool HardDiskImage::write(std::size_t piece, std::span<const std::uint8_t, kPiece> data) {
  if ((piece + 1) * kPiece > image_.size()) {
    return false;
  }
  std::copy(data.begin(), data.end(), writes_[static_cast<std::uint32_t>(piece)].begin());
  return true;
}

std::vector<std::uint8_t> HardDiskImage::contents() const {
  std::vector<std::uint8_t> result = image_;
  for (const auto& [piece, data] : writes_) {
    std::copy(data.begin(), data.end(), result.begin() + static_cast<std::ptrdiff_t>(piece * kPiece));
  }
  return result;
}

void HardDiskImage::read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) {
  (void)read(block * std::size_t{2}, data.first<kPiece>());
  (void)read(block * std::size_t{2} + 1, data.last<kPiece>());
}

void HardDiskImage::write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) {
  (void)write(block * std::size_t{2}, data.first<kPiece>());
  (void)write(block * std::size_t{2} + 1, data.last<kPiece>());
}

void HardDiskImage::sync_writes(emu::StateArchive& archive) {
  auto count = static_cast<std::uint32_t>(writes_.size());
  archive.sync("pieces", count);
  if (archive.is_reading()) {
    writes_.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint32_t piece = 0;
      std::array<std::uint8_t, kPiece> data{};
      archive.sync("piece", piece);
      archive.sync_array("data", std::span(data));
      writes_[piece] = data;
    }
    return;
  }
  for (auto& [number, data] : writes_) {
    std::uint32_t piece = number;
    archive.sync("piece", piece);
    archive.sync_array("data", std::span(data));
  }
}

} // namespace vitrine::devices

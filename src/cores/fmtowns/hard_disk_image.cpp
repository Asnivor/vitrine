// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/hard_disk_image.h"

#include <stdexcept>

namespace vitrine::cores::fmtowns {

HardDiskImage::HardDiskImage(std::vector<std::uint8_t> image) : store_(std::move(image)) { check_size(); }

HardDiskImage::HardDiskImage(const std::filesystem::path& path) : store_(path) { check_size(); }

void HardDiskImage::check_size() const {
  if (store_.size() < devices::ImageStore::kPage || store_.size() % kBlock != 0) {
    throw std::runtime_error("A hard disk image is a whole number of 512-byte blocks.");
  }
}

void HardDiskImage::read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) {
  store_.read(std::uint64_t{block} * kBlock, data);
}

void HardDiskImage::write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) {
  store_.write(std::uint64_t{block} * kBlock, data);
}

} // namespace vitrine::cores::fmtowns

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/apple_blocks/block_disk.h"

#include "devices/storage/floppy/formats/apple/two_img.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::devices {

AppleBlockDisk AppleBlockDisk::load(std::vector<std::uint8_t> file, std::string_view extension) {
  AppleBlockDisk disk;
  disk.extension_ = extension;
  std::size_t length = file.size();
  if (const auto header = apple_disk::TwoImg::parse(file)) {
    if (header->order != apple_disk::TwoImg::Order::ProDos) {
      throw std::runtime_error("The hard disk takes images in ProDOS block order.");
    }
    disk.start_ = header->start;
    length = header->length;
    disk.protected_ = header->write_protected;
  }
  if (length < kBlock || length % kBlock != 0) {
    throw std::runtime_error("A hard disk image is a whole number of 512-byte blocks.");
  }
  if (length / kBlock > 0xFFFFFF) {
    throw std::runtime_error("The hard disk image is too large: a SmartPort block number has 24 bits.");
  }
  disk.dirty_.resize(length / kBlock);
  disk.original_ = file;
  disk.file_ = std::move(file);
  return disk;
}

std::span<const std::uint8_t> AppleBlockDisk::block(std::uint32_t index) const {
  return std::span(file_).subspan(offset(index), kBlock);
}

void AppleBlockDisk::write(std::uint32_t index, std::span<const std::uint8_t> data) {
  std::copy_n(data.begin(), kBlock, file_.begin() + static_cast<std::ptrdiff_t>(offset(index)));
  if (!dirty_[index]) {
    dirty_[index] = true;
    ++dirty_count_;
  }
}

std::optional<std::vector<std::uint8_t>> AppleBlockDisk::written() const {
  if (dirty_count_ == 0) {
    return std::nullopt;
  }
  return file_;
}

void AppleBlockDisk::sync_state(emu::StateArchive& archive) {
  archive.section("Hard disk", 1, [&] {
    archive.sync("Protected", protected_);
    std::uint32_t count = dirty_count_;
    archive.sync("Written", count);
    if (!archive.is_reading()) {
      for (std::uint32_t index = 0; index < blocks(); ++index) {
        if (dirty_[index]) {
          std::uint32_t number = index;
          archive.sync("Block", number);
          archive.sync_array("Data", std::span(file_).subspan(offset(index), kBlock));
        }
      }
      return;
    }
    for (std::uint32_t index = 0; index < blocks(); ++index) {
      if (dirty_[index]) {
        const auto first = static_cast<std::ptrdiff_t>(offset(index));
        std::copy_n(original_.begin() + first, kBlock, file_.begin() + first);
        dirty_[index] = false;
      }
    }
    dirty_count_ = count;
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint32_t number = 0;
      archive.sync("Block", number);
      if (number >= blocks() || dirty_[number]) {
        throw emu::StateError("hard disk: a written block is out of range");
      }
      archive.sync_array("Data", std::span(file_).subspan(offset(number), kBlock));
      dirty_[number] = true;
    }
  });
}

} // namespace vitrine::devices

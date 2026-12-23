// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/hard_disk_image.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::fmtowns {

HardDiskImage::HardDiskImage(std::vector<std::uint8_t> image) : image_(std::move(image)), size_(image_.size()) {
  check_size();
}

HardDiskImage::HardDiskImage(const std::filesystem::path& path)
    : file_(path, std::ios::binary), size_(std::filesystem::file_size(path)) {
  if (!file_.is_open()) {
    throw std::runtime_error("The hard disk image can't be read.");
  }
  check_size();
}

void HardDiskImage::check_size() const {
  if (size_ < kPage || size_ % kBlock != 0) {
    throw std::runtime_error("A hard disk image is a whole number of 512-byte blocks.");
  }
}

void HardDiskImage::read_original(std::uint64_t offset, std::span<std::uint8_t> data) {
  std::ranges::fill(data, std::uint8_t{0});
  if (offset >= size_) {
    return;
  }
  const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(data.size(), size_ - offset));
  if (!file_.is_open()) {
    std::copy_n(image_.begin() + static_cast<std::ptrdiff_t>(offset), count, data.begin());
    return;
  }
  file_.clear();
  file_.seekg(static_cast<std::streamoff>(offset));
  file_.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(count));
}

void HardDiskImage::read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) {
  const std::uint64_t offset = std::uint64_t{block} * kBlock;
  if (const auto page = pages_.find(offset / kPage); page != pages_.end()) {
    std::copy_n(page->second.begin() + static_cast<std::ptrdiff_t>(offset % kPage), kBlock, data.begin());
  } else {
    read_original(offset, data);
  }
}

void HardDiskImage::write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) {
  put_back(std::uint64_t{block} * kBlock, data);
}

void HardDiskImage::put_back(std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  ++writes_;
  while (!bytes.empty()) {
    const auto within = static_cast<std::size_t>(offset % kPage);
    const std::size_t count = std::min(bytes.size(), kPage - within);
    const auto [page, added] = pages_.try_emplace(offset / kPage);
    if (added) {
      read_original(page->first * kPage, page->second);
    }
    std::ranges::copy(bytes.first(count), page->second.begin() + static_cast<std::ptrdiff_t>(within));
    offset += count;
    bytes = bytes.subspan(count);
  }
}

void HardDiskImage::each_written(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& take) const {
  for (const auto& [number, page] : pages_) {
    const std::uint64_t offset = number * kPage;
    take(offset, std::span(page).first(static_cast<std::size_t>(std::min<std::uint64_t>(kPage, size_ - offset))));
  }
}

std::vector<std::uint8_t> HardDiskImage::contents() const {
  std::vector<std::uint8_t> result = image_;
  each_written([&](std::uint64_t offset, std::span<const std::uint8_t> bytes) {
    std::ranges::copy(bytes, result.begin() + static_cast<std::ptrdiff_t>(offset));
  });
  return result;
}

void HardDiskImage::sync_writes(emu::StateArchive& archive) {
  auto count = static_cast<std::uint32_t>(pages_.size());
  archive.sync("pages", count);
  if (archive.is_reading()) {
    pages_.clear();
    ++writes_;
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint64_t number = 0;
      archive.sync("page", number);
      archive.sync_array("data", std::span(pages_[number]));
    }
    return;
  }
  for (auto& [key, page] : pages_) {
    std::uint64_t number = key;
    archive.sync("page", number);
    archive.sync_array("data", std::span(page));
  }
}

} // namespace vitrine::cores::fmtowns

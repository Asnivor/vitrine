// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/harddisk/image/image_store.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::devices {

ImageStore::ImageStore(std::vector<std::uint8_t> image) : image_(std::move(image)), size_(image_.size()) {}

ImageStore::ImageStore(const std::filesystem::path& path) : file_(path, std::ios::binary) {
  std::error_code error;
  size_ = std::filesystem::file_size(path, error);
  if (!file_.is_open() || error) {
    throw std::runtime_error("The hard disk image can't be read.");
  }
}

void ImageStore::read_original(std::uint64_t offset, std::span<std::uint8_t> data) {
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

void ImageStore::read(std::uint64_t offset, std::span<std::uint8_t> data) {
  while (!data.empty()) {
    const auto within = static_cast<std::size_t>(offset % kPage);
    const std::size_t count = std::min(data.size(), kPage - within);
    if (const auto page = pages_.find(offset / kPage); page != pages_.end()) {
      std::copy_n(page->second.begin() + static_cast<std::ptrdiff_t>(within), count, data.begin());
    } else {
      read_original(offset, data.first(count));
    }
    offset += count;
    data = data.subspan(count);
  }
}

void ImageStore::write(std::uint64_t offset, std::span<const std::uint8_t> bytes) {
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

void ImageStore::each_written(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& take) const {
  for (const auto& [number, page] : pages_) {
    const std::uint64_t offset = number * kPage;
    if (offset < size_) {
      take(offset, std::span(page).first(static_cast<std::size_t>(std::min<std::uint64_t>(kPage, size_ - offset))));
    }
  }
}

std::vector<std::uint8_t> ImageStore::contents() const {
  std::vector<std::uint8_t> result = image_;
  each_written([&](std::uint64_t offset, std::span<const std::uint8_t> bytes) {
    std::ranges::copy(bytes, result.begin() + static_cast<std::ptrdiff_t>(offset));
  });
  return result;
}

void ImageStore::sync_writes(emu::StateArchive& archive) {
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

} // namespace vitrine::devices

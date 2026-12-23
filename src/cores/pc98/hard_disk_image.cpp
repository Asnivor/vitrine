// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai fdd/sxsihdd.c (the images' headers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/hard_disk_image.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::pc98 {
namespace {

constexpr std::size_t kHeadBytes = 512;

// The drives of NEC's SASI interface, by the type that its switches give: 33 sectors of 256 bytes to a track.
struct SasiDrive {
  int heads;
  int cylinders;
};
constexpr std::array<SasiDrive, 7> kSasiDrives{{{4, 153}, {4, 310}, {6, 310}, {8, 310}, {4, 615}, {6, 615}, {8, 615}}};
constexpr int kSasiSectors = 33;
constexpr int kSasiSectorBytes = 256;

// The shape that the PC-98's IDE BIOS gives its drives.
constexpr int kIdeHeads = 8;
constexpr int kIdeSectors = 17;

std::uint32_t little(std::span<const std::uint8_t> bytes, std::size_t at, int count) {
  std::uint32_t value = 0;
  for (int i = 0; i < count; ++i) {
    value |= static_cast<std::uint32_t>(bytes[at + static_cast<std::size_t>(i)]) << (8 * i);
  }
  return value;
}

bool starts_with(std::span<const std::uint8_t> bytes, std::string_view text) {
  return bytes.size() >= text.size() && std::equal(text.begin(), text.end(), bytes.begin(), [](char c, std::uint8_t b) {
           return static_cast<std::uint8_t>(c) == b;
         });
}

} // namespace

HardDiskImage::HardDiskImage(std::vector<std::uint8_t> image, std::string_view extension)
    : image_(std::move(image)), size_(image_.size()) {
  read_header(std::span(image_).first(std::min(image_.size(), kHeadBytes)), extension);
}

HardDiskImage::HardDiskImage(const std::filesystem::path& path, std::string_view extension)
    : path_(path), file_(path, std::ios::binary), size_(std::filesystem::file_size(path)) {
  std::array<std::uint8_t, kHeadBytes> head{};
  file_.read(reinterpret_cast<char*>(head.data()), head.size());
  if (!file_) {
    throw std::runtime_error("The hard disk image can't be read.");
  }
  read_header(head, extension);
}

void HardDiskImage::read_header(std::span<const std::uint8_t> head, std::string_view extension) {
  if (head.size() < kHeadBytes) {
    throw std::runtime_error("The hard disk image is too small.");
  }
  if (starts_with(head, "T98HDDIMAGE.R0")) {
    data_start_ = little(head, 0x110, 4);
    cylinders_ = static_cast<int>(little(head, 0x114, 4));
    heads_ = static_cast<int>(little(head, 0x118, 2));
    sectors_ = static_cast<int>(little(head, 0x11A, 2));
    sector_bytes_ = static_cast<int>(little(head, 0x11C, 2));
  } else if (starts_with(head, "VHD1.0")) {
    data_start_ = 0xDC;
    sector_bytes_ = static_cast<int>(little(head, 0x8E, 2));
    sectors_ = head[0x90];
    heads_ = head[0x91];
    cylinders_ = static_cast<int>(little(head, 0x92, 2));
  } else if (starts_with(head, "HDIM")) {
    data_start_ = 512;
    sector_bytes_ = static_cast<int>(little(head, 0x0C, 4));
    cylinders_ = static_cast<int>(little(head, 0x10, 4));
    heads_ = static_cast<int>(little(head, 0x14, 4));
    sectors_ = static_cast<int>(little(head, 0x18, 4));
  } else if (extension == "hdi") {
    data_start_ = little(head, 0x08, 4);
    sector_bytes_ = static_cast<int>(little(head, 0x10, 4));
    sectors_ = static_cast<int>(little(head, 0x14, 4));
    heads_ = static_cast<int>(little(head, 0x18, 4));
    cylinders_ = static_cast<int>(little(head, 0x1C, 4));
  } else if (extension == "thd") {
    data_start_ = 256;
    cylinders_ = static_cast<int>(little(head, 0, 2));
    heads_ = 8;
    sectors_ = kSasiSectors;
    sector_bytes_ = kSasiSectorBytes;
  } else {
    for (const SasiDrive& drive : kSasiDrives) {
      if (size_ == static_cast<std::uint64_t>(drive.heads * drive.cylinders) * kSasiSectors * kSasiSectorBytes) {
        heads_ = drive.heads;
        cylinders_ = drive.cylinders;
        sectors_ = kSasiSectors;
        sector_bytes_ = kSasiSectorBytes;
      }
    }
    if (sector_bytes_ == 0) {
      heads_ = kIdeHeads;
      sectors_ = kIdeSectors;
      sector_bytes_ = static_cast<int>(kSector);
      // An IDE drive gives at most 65,535 cylinders.
      while (size_ / (static_cast<std::uint64_t>(heads_ * sectors_) * kSector) > 65'535) {
        if (heads_ < 16) {
          heads_ = 16;
        } else {
          sectors_ = sectors_ < 63 ? 63 : 255;
        }
      }
      cylinders_ = static_cast<int>(size_ / (static_cast<std::uint64_t>(heads_ * sectors_) * kSector));
    }
  }
  const bool good = cylinders_ > 0 && cylinders_ < 65'536 && heads_ > 0 && heads_ < 256 && sectors_ > 0 &&
                    sectors_ < 256 && (sector_bytes_ == 256 || sector_bytes_ == 512 || sector_bytes_ == 1024);
  if (!good || size_ < data_start_ + std::uint64_t{blocks()} * static_cast<std::uint64_t>(sector_bytes_)) {
    throw std::runtime_error("This isn't a hard disk image that the PC-98 can use, or it is cut short.");
  }
}

int HardDiskImage::sasi_type() const {
  if (sectors_ == kSasiSectors && sector_bytes_ == kSasiSectorBytes) {
    for (std::size_t i = 0; i < kSasiDrives.size(); ++i) {
      if (kSasiDrives[i].heads == heads_ && kSasiDrives[i].cylinders == cylinders_) {
        return static_cast<int>(i);
      }
    }
  }
  return -1;
}

// ---- the bytes ----

void HardDiskImage::read_original(std::uint64_t offset, std::span<std::uint8_t> data) {
  std::ranges::fill(data, std::uint8_t{0});
  if (offset >= size_) {
    return;
  }
  const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(data.size(), size_ - offset));
  if (path_.empty()) {
    std::copy_n(image_.begin() + static_cast<std::ptrdiff_t>(offset), count, data.begin());
    return;
  }
  file_.clear();
  file_.seekg(static_cast<std::streamoff>(offset));
  file_.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(count));
}

HardDiskImage::Page& HardDiskImage::written_page(std::uint64_t number) {
  const auto [page, added] = pages_.try_emplace(number);
  if (added) {
    read_original(number * kPage, page->second);
  }
  return page->second;
}

void HardDiskImage::read_block(std::uint32_t block, std::span<std::uint8_t> data) {
  std::uint64_t offset = data_start_ + std::uint64_t{block} * static_cast<std::uint64_t>(sector_bytes_);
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

void HardDiskImage::write_block(std::uint32_t block, std::span<const std::uint8_t> data) {
  put_back(data_start_ + std::uint64_t{block} * static_cast<std::uint64_t>(sector_bytes_), data);
}

void HardDiskImage::put_back(std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  ++writes_;
  while (!bytes.empty()) {
    const auto within = static_cast<std::size_t>(offset % kPage);
    const std::size_t count = std::min(bytes.size(), kPage - within);
    std::ranges::copy(bytes.first(count), written_page(offset / kPage).begin() + static_cast<std::ptrdiff_t>(within));
    offset += count;
    bytes = bytes.subspan(count);
  }
}

std::vector<std::uint8_t> HardDiskImage::contents() const {
  std::vector<std::uint8_t> result = image_;
  each_written([&](std::uint64_t offset, std::span<const std::uint8_t> bytes) {
    std::ranges::copy(bytes, result.begin() + static_cast<std::ptrdiff_t>(offset));
  });
  return result;
}

void HardDiskImage::each_written(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& take) const {
  for (const auto& [number, page] : pages_) {
    const std::uint64_t offset = number * kPage;
    take(offset, std::span(page).first(static_cast<std::size_t>(std::min<std::uint64_t>(kPage, size_ - offset))));
  }
}

void HardDiskImage::sync_writes(emu::StateArchive& archive) {
  auto count = static_cast<std::uint32_t>(pages_.size());
  archive.sync("written_pages", count);
  if (archive.is_reading()) {
    pages_.clear();
    ++writes_;
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint64_t number = 0;
      archive.sync("page", number);
      archive.sync_array("bytes", std::span(pages_[number]));
    }
    return;
  }
  for (auto& [number, page] : pages_) {
    std::uint64_t at = number;
    archive.sync("page", at);
    archive.sync_array("bytes", std::span(page));
  }
}

} // namespace vitrine::cores::pc98

// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5 fdd/sxsihdd.c (the images' headers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/hard_disk_image.h"

#include <algorithm>
#include <array>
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

HardDiskImage::HardDiskImage(std::vector<std::uint8_t> image, std::string_view extension) : store_(std::move(image)) {
  read_header(extension);
}

HardDiskImage::HardDiskImage(const std::filesystem::path& path, std::string_view extension) : store_(path) {
  read_header(extension);
}

void HardDiskImage::read_header(std::string_view extension) {
  const std::uint64_t size = store_.size();
  if (size < kHeadBytes) {
    throw std::runtime_error("The hard disk image is too small.");
  }
  std::array<std::uint8_t, kHeadBytes> head{};
  store_.read(0, head);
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
      if (size == static_cast<std::uint64_t>(drive.heads * drive.cylinders) * kSasiSectors * kSasiSectorBytes) {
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
      while (size / (static_cast<std::uint64_t>(heads_ * sectors_) * kSector) > 65'535) {
        if (heads_ < 16) {
          heads_ = 16;
        } else {
          sectors_ = sectors_ < 63 ? 63 : 255;
        }
      }
      cylinders_ = static_cast<int>(size / (static_cast<std::uint64_t>(heads_ * sectors_) * kSector));
    }
  }
  const bool good = cylinders_ > 0 && cylinders_ < 65'536 && heads_ > 0 && heads_ < 256 && sectors_ > 0 &&
                    sectors_ < 256 && (sector_bytes_ == 256 || sector_bytes_ == 512 || sector_bytes_ == 1024);
  if (!good || size < data_start_ + std::uint64_t{blocks()} * static_cast<std::uint64_t>(sector_bytes_)) {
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

void HardDiskImage::read_block(std::uint32_t block, std::span<std::uint8_t> data) { store_.read(offset(block), data); }

void HardDiskImage::write_block(std::uint32_t block, std::span<const std::uint8_t> data) {
  store_.write(offset(block), data);
}

} // namespace vitrine::cores::pc98

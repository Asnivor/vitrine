// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/disk_image.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <libchdr/chd.h>
#include <stdexcept>

namespace vitrine::devices {

// Where the sectors come from: bytes in memory, a CHD in memory, or a file.
struct DiskImage::Source {
  std::vector<std::uint8_t> bytes;
  std::size_t position = 0; // libchdr's
  chd_file* chd = nullptr;
  std::uint32_t hunk_bytes = 0;
  std::vector<std::uint8_t> hunk;
  std::int64_t cached_hunk = -1;
  std::ifstream file;
  std::uint64_t size = 0;
  std::optional<DiskShape> shape;

  ~Source() {
    if (chd != nullptr) {
      chd_close(chd);
    }
  }

  static std::uint64_t chd_size(void* self) { return static_cast<Source*>(self)->bytes.size(); }
  static std::size_t chd_read_bytes(void* buffer, std::size_t size, std::size_t count, void* self) {
    auto& source = *static_cast<Source*>(self);
    const std::size_t start = std::min(source.position, source.bytes.size());
    const std::size_t length = std::min(size * count, source.bytes.size() - start);
    std::memcpy(buffer, source.bytes.data() + start, length);
    source.position += length;
    return size == 0 ? 0 : length / size;
  }
  static int chd_close_file(void*) { return 0; }
  static int chd_seek(void* self, std::int64_t offset, int whence) {
    auto& source = *static_cast<Source*>(self);
    const std::int64_t base = whence == SEEK_SET   ? 0
                              : whence == SEEK_CUR ? static_cast<std::int64_t>(source.position)
                                                   : static_cast<std::int64_t>(source.bytes.size());
    if (base + offset < 0) {
      return -1;
    }
    source.position = static_cast<std::size_t>(base + offset);
    return 0;
  }

  void open_chd() {
    static const core_file_callbacks kCallbacks{&Source::chd_size, &Source::chd_read_bytes, &Source::chd_close_file,
                                                &Source::chd_seek};
    if (chd_open_core_file_callbacks(&kCallbacks, this, CHD_OPEN_READ, nullptr, &chd) != CHDERR_NONE) {
      chd = nullptr;
      throw std::runtime_error("The CHD could not be opened. One that only holds changes to another can't be used.");
    }
    char text[256] = {};
    std::uint32_t length = 0;
    int cylinders = 0;
    int heads = 0;
    int sectors = 0;
    int sector_bytes = 0;
    if (chd_get_metadata(chd, HARD_DISK_METADATA_TAG, 0, text, sizeof(text) - 1, &length, nullptr, nullptr) !=
            CHDERR_NONE ||
        std::sscanf(text, HARD_DISK_METADATA_FORMAT, &cylinders, &heads, &sectors, &sector_bytes) != 4) {
      throw std::runtime_error("The CHD isn't a hard disk's.");
    }
    if (sector_bytes != static_cast<int>(kSectorBytes)) {
      throw std::runtime_error("The CHD's sectors aren't of 512 bytes.");
    }
    shape = DiskShape{cylinders, heads, sectors};
    const chd_header* header = chd_get_header(chd);
    hunk_bytes = header->hunkbytes;
    size = header->logicalbytes;
    hunk.resize(hunk_bytes);
  }
};

namespace {

constexpr std::uint64_t kMostSectors = std::uint64_t{1} << 32;

bool is_chd(std::span<const std::uint8_t> bytes) {
  return bytes.size() >= 8 && std::memcmp(bytes.data(), "MComprHD", 8) == 0;
}

} // namespace

DiskImage::DiskImage(std::unique_ptr<Source> source) : source_(std::move(source)) {
  sectors_ = source_->size / kSectorBytes;
  if (sectors_ == 0 || sectors_ > kMostSectors) {
    throw std::runtime_error("A hard disk image is a whole number of 512-byte sectors.");
  }
  shape_ = find_shape();
}

DiskImage::~DiskImage() = default;

std::shared_ptr<DiskImage> DiskImage::open(std::vector<std::uint8_t> bytes) {
  auto source = std::make_unique<Source>();
  const bool compressed = is_chd(bytes);
  source->size = bytes.size();
  source->bytes = std::move(bytes);
  if (compressed) {
    source->open_chd();
  } else if (source->size % kSectorBytes != 0) {
    throw std::runtime_error("A hard disk image is a whole number of 512-byte sectors.");
  }
  return std::shared_ptr<DiskImage>(new DiskImage(std::move(source)));
}

std::shared_ptr<DiskImage> DiskImage::open_file(const std::filesystem::path& path) {
  auto source = std::make_unique<Source>();
  source->file.open(path, std::ios::binary);
  std::error_code error;
  source->size = std::filesystem::file_size(path, error);
  if (!source->file || error) {
    throw std::runtime_error("The hard disk image could not be opened.");
  }
  std::array<char, 8> start{};
  source->file.read(start.data(), start.size());
  if (std::memcmp(start.data(), "MComprHD", start.size()) == 0) {
    // Compressed, it is seldom too large to be held.
    source->bytes.resize(static_cast<std::size_t>(source->size));
    source->file.seekg(0);
    source->file.read(reinterpret_cast<char*>(source->bytes.data()), static_cast<std::streamsize>(source->size));
    source->file.close();
    source->open_chd();
  }
  return std::shared_ptr<DiskImage>(new DiskImage(std::move(source)));
}

bool DiskImage::file_backed() const { return source_->file.is_open(); }

bool DiskImage::read_original(std::uint64_t sector, std::span<std::uint8_t, kSectorBytes> data) const {
  Source& source = *source_;
  const std::uint64_t offset = sector * kSectorBytes;
  if (source.chd != nullptr) {
    const auto hunk = static_cast<std::int64_t>(offset / source.hunk_bytes);
    if (hunk != source.cached_hunk) {
      source.cached_hunk = -1;
      if (chd_read(source.chd, static_cast<std::uint32_t>(hunk), source.hunk.data()) != CHDERR_NONE) {
        return false;
      }
      source.cached_hunk = hunk;
    }
    std::copy_n(source.hunk.begin() + static_cast<std::ptrdiff_t>(offset % source.hunk_bytes), kSectorBytes,
                data.begin());
    return true;
  }
  if (source.file.is_open()) {
    source.file.clear();
    source.file.seekg(static_cast<std::streamoff>(offset));
    source.file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(kSectorBytes));
    return source.file.gcount() == static_cast<std::streamsize>(kSectorBytes);
  }
  std::copy_n(source.bytes.begin() + static_cast<std::ptrdiff_t>(offset), kSectorBytes, data.begin());
  return true;
}

bool DiskImage::read(std::uint64_t sector, std::span<std::uint8_t, kSectorBytes> data) const {
  if (sector >= sectors_) {
    return false;
  }
  if (const auto written = writes_.find(sector); written != writes_.end()) {
    std::copy(written->second.begin(), written->second.end(), data.begin());
    return true;
  }
  return read_original(sector, data);
}

bool DiskImage::write(std::uint64_t sector, std::span<const std::uint8_t, kSectorBytes> data) {
  if (sector >= sectors_) {
    return false;
  }
  std::copy(data.begin(), data.end(), writes_[sector].begin());
  ++changes_;
  return true;
}

void DiskImage::for_each_write(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const {
  for (const auto& [sector, data] : writes_) {
    use(sector, data);
  }
}

std::vector<std::uint8_t> DiskImage::contents() const {
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(sectors_ * kSectorBytes));
  for (std::uint64_t sector = 0; sector < sectors_; ++sector) {
    (void)read(sector, std::span<std::uint8_t, kSectorBytes>(bytes.data() + sector * kSectorBytes, kSectorBytes));
  }
  return bytes;
}

// The last sector of a partition is at the end of a track and of a cylinder, so its address gives the heads and
// sectors.
DiskShape DiskImage::find_shape() const {
  if (source_->shape) {
    return *source_->shape;
  }
  constexpr std::size_t kTable = 0x1BE;
  constexpr std::size_t kEntryBytes = 16;
  constexpr int kEntries = 4;
  int heads = 0;
  int sectors = 0;
  Sector first{};
  if (read_original(0, first) && first[510] == 0x55 && first[511] == 0xAA) {
    for (int entry = 0; entry < kEntries && heads == 0; ++entry) {
      const std::size_t at = kTable + static_cast<std::size_t>(entry) * kEntryBytes;
      const int last_head = first[at + 5];
      const int last_sector = first[at + 6] & 0x3F;
      if (first[at + 4] != 0 && last_sector != 0) {
        heads = last_head + 1;
        sectors = last_sector;
      }
    }
  }
  if (heads == 0) {
    // The XT's own 10 MB drive and its relatives have 17 sectors; an IDE drive is given 63.
    const bool small = sectors_ % 17 == 0 && sectors_ <= std::uint64_t{1024} * 16 * 17;
    sectors = small ? 17 : 63;
    heads = small ? (sectors_ / 17 % 4 == 0 && sectors_ <= std::uint64_t{1024} * 4 * 17 ? 4 : 8) : 16;
  }
  const auto cylinders = sectors_ / static_cast<std::uint64_t>(heads * sectors);
  return {static_cast<int>(std::max<std::uint64_t>(cylinders, 1)), heads, sectors};
}

void DiskImage::sync_writes(emu::StateArchive& archive) {
  archive.section("disk writes", 1, [&] {
    auto count = static_cast<std::uint64_t>(writes_.size());
    archive.sync("count", count);
    if (archive.is_reading()) {
      writes_.clear();
      ++changes_;
      for (std::uint64_t i = 0; i < count; ++i) {
        std::uint64_t sector = 0;
        archive.sync("sector", sector);
        archive.sync_array("data", std::span(writes_[sector]));
      }
      return;
    }
    for (auto& [number, data] : writes_) {
      std::uint64_t sector = number;
      archive.sync("sector", sector);
      archive.sync_array("data", std::span(data));
    }
  });
}

} // namespace vitrine::devices

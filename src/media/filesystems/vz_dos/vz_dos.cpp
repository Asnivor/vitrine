// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <utility>

namespace vitrine::media {
namespace {

constexpr std::size_t kTracks = 40;
constexpr std::size_t kSectors = 16;
constexpr std::size_t kSector = 128;
constexpr std::size_t kData = 126;
constexpr std::size_t kDisk = kTracks * kSectors * kSector;
constexpr std::size_t kDirectorySectors = kSectors - 1;
constexpr std::size_t kEntries = kDirectorySectors * 8;

// The DOS's physical sector order within a track. VZ DOS sectors are interleaved on the physical track: flat sector
// dumps may contain this order instead of logical sector number order.
constexpr std::array<std::uint8_t, kSectors> kSectorMap = {0, 11, 6, 1, 12, 7, 2, 13, 8, 3, 14, 9, 4, 15, 10, 5};

class VzInterleaveSource final : public Source {
public:
  explicit VzInterleaveSource(std::shared_ptr<const Source> source) : source_(std::move(source)) {}

  [[nodiscard]] std::uint64_t size() const override { return kDisk; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    bool good = true;
    while (!out.empty()) {
      const auto count = std::min<std::size_t>(out.size(), kSector - offset % kSector);
      good = source_->read(place(offset), out.first(count)) && good;
      offset += count;
      out = out.subspan(count);
    }
    return good;
  }
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override { return source_->where(place(offset)); }

private:
  static std::uint64_t place(std::uint64_t offset) {
    const auto n = offset / kSector;
    const auto found = std::ranges::find(kSectorMap, static_cast<std::uint8_t>(n % kSectors)) - kSectorMap.begin();
    return (n / kSectors * kSectors + static_cast<std::uint64_t>(found)) * kSector + offset % kSector;
  }

  std::shared_ptr<const Source> source_;
};

std::uint64_t sector_offset(std::uint64_t track, std::uint64_t sector) { return (track * kSectors + sector) * kSector; }

class VzDos final : public FilingSystem {
public:
  explicit VzDos(std::shared_ptr<const Source> source) : source_(std::move(source)) { good_ = read_directory(); }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "VZ DOS"; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_sectors_ * kSector; }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return files_; }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData out;
    std::set<std::pair<std::uint64_t, std::uint64_t>> seen;
    std::uint64_t track = file.where >> 32;
    std::uint64_t sector = file.where & 0xFFFFFFFF;
    std::uint64_t remaining = file.size;

    while (remaining != 0) {
      if (track < 1 || track >= kTracks || sector >= kSectors) {
        out.problem = "its chain leaves the disk";
        break;
      }
      if (!seen.insert({track, sector}).second) {
        out.problem = "the chain of blocks loops";
        break;
      }
      const std::uint64_t offset = sector_offset(track, sector);
      const std::size_t count = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, kData));
      const std::size_t before = out.bytes.size();
      out.bytes.resize(before + count);
      if (!source_->read(offset, std::span(out.bytes).subspan(before, count))) {
        out.bad.push_back({before, count});
      }
      remaining -= count;
      if (remaining == 0) {
        break;
      }
      const auto link = source_->bytes(offset + kData, 2);
      track = link[0];
      sector = link[1];
      if (track == 0 && sector == 0) {
        out.problem = "its chain ends before the file's length";
        break;
      }
    }

    return out;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    constexpr std::uint64_t kAllSectors = kTracks * kSectors;
    BlockUse use(kAllSectors, "sector");
    use.reserve(0, kSectors);

    for (const auto& file : files_) {
      std::set<std::pair<std::uint64_t, std::uint64_t>> seen;
      std::uint64_t track = file.where >> 32;
      std::uint64_t sector = file.where & 0xFFFFFFFF;
      std::uint64_t remaining = file.size;
      while (remaining != 0) {
        if (track < 1 || track >= kTracks || sector >= kSectors) {
          faults.add(file.name, "its chain leaves the disk");
          break;
        }
        if (!seen.insert({track, sector}).second) {
          faults.add(file.name, "its chain of sectors loops");
          break;
        }
        (void)use.claim(track * kSectors + sector, file.name);
        remaining = remaining > kData ? remaining - kData : 0;
        if (remaining == 0) {
          break;
        }
        const auto link = source_->bytes(sector_offset(track, sector) + kData, 2);
        track = link[0];
        sector = link[1];
        if (track == 0 && sector == 0) {
          faults.add(file.name, "its chain ends before the file's length");
          break;
        }
      }
    }

    use.note_shared(faults, false);
    if (!faults.found().empty()) {
      return;
    }

    const auto map = source_->bytes(sector_offset(0, 15), kSector);
    constexpr std::uint64_t kMapped = (kTracks - 1) * kSectors;
    std::uint64_t in_danger = 0;
    std::uint64_t lost = 0;
    for (std::uint64_t n = 0; n < kMapped; ++n) {
      if (n / 8 >= map.size()) {
        break;
      }
      const bool free = (map[static_cast<std::size_t>(n / 8)] & (1u << (n % 8))) == 0;
      const bool used = use.taken(kSectors + n);
      in_danger += free && used ? 1 : 0;
      lost += !free && !used ? 1 : 0;
    }
    if (in_danger != 0) {
      (void)faults.add({}, std::format("{} marked as free, but {} with files",
                                       in_danger == 1 ? "1 sector is" : std::format("{} sectors are", in_danger),
                                       in_danger == 1 ? "it has" : "they have"));
    }
    if (lost != 0) {
      (void)faults.add_minor({}, std::format("{} marked as used, but no file has {}", lost, lost == 1 ? "it" : "them"),
                             {});
    }
  }

private:
  bool read_directory() {
    std::size_t active = 0;
    for (std::size_t n = 0; n < kEntries; ++n) {
      const auto sector = source_->bytes(sector_offset(0, n / 8), kSector);
      const auto entry = std::span(sector).subspan((n % 8) * 16, 16);
      const std::uint8_t kind = entry[0];
      if (kind == 0x00) {
        if (active != 0) {
          return calculate_free();
        }
        return false;
      }
      if (kind == 0x01) {
        continue;
      }
      if (kind != 'T' && kind != 'B' && kind != 'D') {
        return false;
      }
      if (entry[1] != ':') {
        return false;
      }
      bool printable = true;
      bool named = false;
      std::string name;
      for (std::size_t i = 2; i < 10; ++i) {
        const std::uint8_t c = entry[i];
        if (c < 0x20 || c >= 0x7F) {
          printable = false;
        }
        name.push_back(static_cast<char>(c));
      }
      name.erase(name.find_last_not_of(' ') + 1);
      for (const char c : name) {
        named = named || c != ' ';
      }
      if (!printable || !named) {
        return false;
      }
      const std::uint64_t first_track = entry[10];
      const std::uint64_t first_sector = entry[11];
      if (first_track < 1 || first_track >= kTracks || first_sector >= kSectors) {
        return false;
      }
      const std::uint64_t start = entry[12] | static_cast<std::uint64_t>(entry[13]) << 8;
      const std::uint64_t end = entry[14] | static_cast<std::uint64_t>(entry[15]) << 8;
      if (end < start) {
        return false;
      }
      FileEntry file;
      file.name = std::move(name);
      file.kind = kind == 'T' ? "BASIC" : kind == 'B' ? "machine code" : "data";
      file.size = end - start;
      file.where = first_track << 32 | first_sector;
      files_.push_back(std::move(file));
      ++active;
    }
    return active != 0 ? calculate_free() : false;
  }

  bool calculate_free() {
    const auto map = source_->bytes(sector_offset(0, 15), kSector);
    std::uint64_t used = 0;
    constexpr std::size_t kMapped = (kTracks - 1) * kSectors;
    for (std::size_t n = 0; n < kMapped; ++n) {
      if ((map[n / 8] & static_cast<std::uint8_t>(1u << (n % 8))) != 0) {
        ++used;
      }
    }
    free_sectors_ = kMapped - used;
    return true;
  }

  std::shared_ptr<const Source> source_;
  std::vector<FileEntry> files_;
  std::uint64_t free_sectors_ = 0;
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_vz_dos(std::shared_ptr<const Source> source) {
  if (source->size() != kDisk) {
    return nullptr;
  }
  for (const auto& order : {source, std::shared_ptr<const Source>(std::make_shared<VzInterleaveSource>(source))}) {
    auto files = std::make_unique<VzDos>(order);
    if (files->plausible()) {
      return files;
    }
  }
  return nullptr;
}

} // namespace vitrine::media

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

  [[nodiscard]] bool can_change() const override { return true; }

  // A .vz file says what it is and where it goes; the directory does here.
  [[nodiscard]] NewFile as_stored(NewFile file) const override {
    constexpr std::size_t kHeader = 24, kKind = 21;
    const auto& bytes = file.bytes;
    const bool vz = bytes.size() > kHeader && bytes[0] == 'V' && bytes[1] == 'Z' && bytes[2] == 'F' &&
                    (bytes[kKind] == 0xF0 || bytes[kKind] == 0xF1);
    if (vz) {
      file.kind = kind_text(bytes[kKind] == 0xF0 ? 'T' : 'B', bytes[kKind + 1] | bytes[kKind + 2] << 8);
      file.bytes.erase(file.bytes.begin(), file.bytes.begin() + kHeader);
    } else if (file.kind.empty() && (file.name.ends_with(".bas") || file.name.ends_with(".BAS"))) {
      file.kind = kBasic;
    } else {
      return file;
    }
    file.name.resize(std::min(file.name.size(), file.name.rfind('.')));
    return file;
  }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto [kind, start] = kind_of(file);
    const std::span<const std::uint8_t> bytes = file.bytes;
    std::string name;
    for (const char c : file.name) {
      if (name.size() == 8) {
        break;
      }
      const auto u = static_cast<unsigned char>(c);
      if (u > 0x20 && u < 0x7F && c != ':' && c != '*') {
        name.push_back(static_cast<char>(std::toupper(u)));
      }
    }
    if (name.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    name.resize(8, ' ');
    for (const auto& old : files_) {
      if (old.name == name.substr(0, name.find_last_not_of(' ') + 1)) {
        throw std::runtime_error("there is a file called \"" + old.name + "\" on it already");
      }
    }
    if (bytes.size() > 0xFFFFu - start) {
      throw std::runtime_error("it is too large for VZ DOS");
    }

    std::optional<std::size_t> directory_slot;
    for (std::size_t n = 0; n < kEntries; ++n) {
      const auto sector = source_->bytes(sector_offset(0, n / 8), kSector);
      const auto entry = std::span(sector).subspan((n % 8) * 16, 16);
      if (entry[0] == 0x00 || entry[0] == 0x01) {
        directory_slot = n;
        break;
      }
    }
    if (!directory_slot) {
      throw std::runtime_error("the disk's directory is full");
    }

    const std::size_t sectors_needed = std::max<std::size_t>(1, (bytes.size() + kData - 1) / kData);
    auto map = source_->bytes(sector_offset(0, 15), kSector);
    std::vector<std::size_t> places;
    constexpr std::size_t kMapped = (kTracks - 1) * kSectors;
    for (std::size_t n = 0; n < kMapped && places.size() < sectors_needed; ++n) {
      if ((map[n / 8] & static_cast<std::uint8_t>(1u << (n % 8))) == 0) {
        places.push_back(n);
      }
    }
    if (places.size() != sectors_needed) {
      throw std::runtime_error("there isn't enough room on the disk");
    }

    for (std::size_t n = 0; n < places.size(); ++n) {
      const std::size_t mapped = places[n];
      map[mapped / 8] |= static_cast<std::uint8_t>(1u << (mapped % 8));
      const std::size_t track = mapped / kSectors + 1;
      const std::size_t sector = mapped % kSectors;
      std::array<std::uint8_t, kSector> data{};
      const std::size_t from = n * kData;
      const std::size_t count = std::min(kData, bytes.size() - std::min(bytes.size(), from));
      if (from < bytes.size()) {
        std::ranges::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(from), count, data.begin());
      }
      data[kData] = n + 1 < places.size() ? static_cast<std::uint8_t>(places[n + 1] / kSectors + 1) : 0;
      data[kData + 1] = n + 1 < places.size() ? static_cast<std::uint8_t>(places[n + 1] % kSectors) : 0;
      disk.write(*source_, sector_offset(track, sector), data);
    }

    disk.write(*source_, sector_offset(0, 15), map);
    std::vector<std::uint8_t> directory_sector = source_->bytes(sector_offset(0, *directory_slot / 8), kSector);
    auto entry = std::span(directory_sector).subspan((*directory_slot % 8) * 16, 16);
    entry[0] = kind;
    entry[1] = ':';
    std::ranges::copy(name, entry.begin() + 2);
    entry[10] = static_cast<std::uint8_t>(places[0] / kSectors + 1);
    entry[11] = static_cast<std::uint8_t>(places[0] % kSectors);
    put_le16(entry, 12, start);
    put_le16(entry, 14, static_cast<std::uint16_t>(start + bytes.size()));
    disk.write(*source_, sector_offset(0, *directory_slot / 8), directory_sector);
    return name.substr(0, name.find_last_not_of(' ') + 1);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    std::uint64_t track = file.where >> 32;
    std::uint64_t sector = file.where & 0xFFFFFFFF;
    std::uint64_t remaining = file.size == 0 ? 1 : file.size;
    auto map = source_->bytes(sector_offset(0, 15), kSector);
    std::set<std::pair<std::uint64_t, std::uint64_t>> seen;
    while (remaining != 0) {
      if (track < 1 || track >= kTracks || sector >= kSectors || !seen.insert({track, sector}).second) {
        break;
      }
      const std::size_t mapped = (track - 1) * kSectors + sector;
      map[mapped / 8] &= static_cast<std::uint8_t>(~(1u << (mapped % 8)));
      remaining = remaining > kData ? remaining - kData : 0;
      if (remaining == 0) {
        break;
      }
      const auto link = source_->bytes(sector_offset(track, sector) + kData, 2);
      track = link[0];
      sector = link[1];
      if (track == 0 && sector == 0) {
        break;
      }
    }
    disk.write(*source_, sector_offset(0, 15), map);

    for (std::size_t n = 0; n < kEntries; ++n) {
      std::vector<std::uint8_t> directory_sector = source_->bytes(sector_offset(0, n / 8), kSector);
      auto entry = std::span(directory_sector).subspan((n % 8) * 16, 16);
      if (entry[0] != 0 && entry[0] != 1 && name_at(entry) == file.name) {
        entry[0] = 0x01;
        disk.write(*source_, sector_offset(0, n / 8), directory_sector);
        break;
      }
    }
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    std::string name;
    for (const char c : wanted) {
      if (name.size() == 8) {
        break;
      }
      const auto u = static_cast<unsigned char>(c);
      if (u > 0x20 && u < 0x7F && c != ':' && c != '*') {
        name.push_back(static_cast<char>(std::toupper(u)));
      }
    }
    if (name.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    name.resize(8, ' ');
    const std::string shown_name = name.substr(0, name.find_last_not_of(' ') + 1);
    for (const auto& old : files_) {
      if (old.name == shown_name && old.name != file.name) {
        throw std::runtime_error("there is a file called \"" + old.name + "\" on it already");
      }
    }
    for (std::size_t n = 0; n < kEntries; ++n) {
      std::vector<std::uint8_t> directory_sector = source_->bytes(sector_offset(0, n / 8), kSector);
      auto entry = std::span(directory_sector).subspan((n % 8) * 16, 16);
      if (entry[0] != 0 && entry[0] != 1 && name_at(entry) == file.name) {
        std::ranges::copy(name, entry.begin() + 2);
        disk.write(*source_, sector_offset(0, n / 8), directory_sector);
        break;
      }
    }
    return shown_name;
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
  static constexpr int kBasicStart = 0x7AE9; // where the ROM keeps a program
  static constexpr std::string_view kBasic = "BASIC", kMachineCode = "machine code", kPlain = "data";

  // As a file's `kind` says it: "BASIC", "machine code at 8000".
  [[nodiscard]] static std::string kind_text(std::uint8_t kind, int start) {
    const auto word = kind == 'T' ? kBasic : kind == 'B' ? kMachineCode : kPlain;
    return start == (kind == 'T' ? kBasicStart : 0) ? std::string(word) : std::format("{} at {:04X}", word, start);
  }
  [[nodiscard]] static std::pair<std::uint8_t, std::uint16_t> kind_of(const NewFile& file) {
    const bool basic = file.kind.starts_with(kBasic);
    int start = basic ? kBasicStart : 0;
    if (const auto at = file.kind.find(" at "); at != std::string::npos) {
      std::from_chars(file.kind.data() + at + 4, file.kind.data() + file.kind.size(), start, 16);
    }
    return {static_cast<std::uint8_t>(basic                                 ? 'T'
                                      : file.kind.starts_with(kMachineCode) ? 'B'
                                                                            : 'D'),
            static_cast<std::uint16_t>(start)};
  }

  [[nodiscard]] static std::string name_at(std::span<const std::uint8_t> entry) {
    std::string name(entry.begin() + 2, entry.begin() + 10);
    name.erase(name.find_last_not_of(' ') + 1);
    return name;
  }

  static void put_le16(std::span<std::uint8_t> data, std::size_t at, std::uint16_t value) {
    data[at] = static_cast<std::uint8_t>(value);
    data[at + 1] = static_cast<std::uint8_t>(value >> 8);
  }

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
      file.kind = kind_text(kind, static_cast<int>(start));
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

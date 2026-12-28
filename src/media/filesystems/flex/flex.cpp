// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// FLEX for the 6800/6809: 256-byte sectors, tracks numbered from zero and sectors from one. Track zero sector three is
// the system record and sector five starts the directory; directory and file sectors link with track/sector pairs.

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256;

class Flex : public FilingSystem {
public:
  explicit Flex(std::shared_ptr<const Source> source) : source_(std::move(source)) {
    const auto system = source_->bytes(2 * kSector, kSector);
    const auto last_track = system[38];
    const auto last_sector = system[39];
    sectors_per_track_ = last_sector;
    const std::uint64_t sectors = (std::uint64_t{last_track} + 1) * last_sector;
    max_track_ = last_track;
    max_tracks_ = last_track + 1;
    if (last_track == 0 || last_sector == 0 || source_->size() + kSector < sectors * kSector ||
        !printable(16, 11, system) || !free_or_place(system[29], system[30]) ||
        !free_or_place(system[31], system[32])) {
      return;
    }
    volume_name_ = padded(system, 16, 11, 0);
    free_sectors_ = be16(system, 33);
    if (system[35] > 12 || system[36] > 31 || free_sectors_ > sectors) {
      return;
    }

    std::set<std::uint64_t> seen_directory;
    std::uint64_t track = 0, sector = 5;
    for (unsigned step = 0; step < sectors; ++step) {
      if (track >= last_track + 1 || sector == 0 || sector > sectors_per_track_) {
        return;
      }
      const auto offset = sector_offset(track, sector);
      if (offset >= source_->size() || !seen_directory.insert(offset).second) {
        return;
      }
      const auto directory = source_->bytes(offset, kSector);
      for (std::size_t n = 0; n < 10; ++n) {
        const auto at = 16 + n * 24;
        const auto status = directory[at];
        if (status == 0) {
          good_ = true;
          return;
        }
        if (status == 0xFF) {
          continue;
        }
        if (!printable(at, 8, directory) || !printable(at + 8, 3, directory)) {
          return;
        }
        const auto first_track = directory[at + 13];
        const auto first_sector = directory[at + 14];
        // a file with nothing in it is nowhere
        if (!free_or_place(first_track, first_sector) || !free_or_place(directory[at + 15], directory[at + 16])) {
          return;
        }
        const auto count = be16(directory, at + 17);
        if (count > sectors) {
          return;
        }
      }
      const auto next_track = directory[0];
      const auto next_sector = directory[1];
      if (next_track == 0 && next_sector == 0) {
        good_ = true;
        return;
      }
      track = next_track;
      sector = next_sector;
    }
  }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "FLEX"; }
  [[nodiscard]] std::string label() const override { return volume_name_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_sectors_ * kSector; }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    std::uint64_t track = 0, sector = 5;
    std::set<std::uint64_t> seen_directory;
    for (unsigned step = 0; good_ && step < max_tracks_ * sectors_per_track_; ++step) {
      const auto offset = sector_offset(track, sector);
      if (offset >= source_->size() || !seen_directory.insert(offset).second) {
        break;
      }
      const auto directory = source_->bytes(offset, kSector);
      for (std::size_t n = 0; n < 10; ++n) {
        const auto at = 16 + n * 24;
        const auto status = directory[at];
        if (status == 0) {
          return out;
        }
        if (status == 0xFF) {
          continue;
        }
        FileEntry file;
        file.name = padded(directory, at, 8, 0);
        const auto extension = padded(directory, at + 8, 3, 0);
        if (!extension.empty()) {
          file.name += "." + extension;
        }
        file.where = directory[at + 14] == 0 ? 0 : sector_offset(directory[at + 13], directory[at + 14]);
        file.more = be16(directory, at + 17);
        file.size = file.more * 252;
        const auto attributes = directory[at + 11];
        if ((attributes & 0x80) != 0) {
          file.attributes = "write-protected";
        }
        if ((attributes & 0x40) != 0) {
          file.attributes += file.attributes.empty() ? "delete-protected" : ", delete-protected";
        }
        if ((attributes & 0x10) != 0) {
          file.attributes += file.attributes.empty() ? "hidden" : ", hidden";
        }
        const auto month = directory[at + 21], day = directory[at + 22], year = directory[at + 23];
        if (month != 0 && day != 0 && month <= 12 && day <= 31) {
          file.date = std::format("{}-{:02}-{:02}", (year < 70 ? 2000 : 1900) + year, month, day);
        }
        out.push_back(std::move(file));
      }
      const auto next_track = directory[0];
      const auto next_sector = directory[1];
      if (next_track == 0 && next_sector == 0) {
        break;
      }
      track = next_track;
      sector = next_sector;
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    std::set<std::uint64_t> seen;
    std::uint64_t track = 0, sector = 0;
    sector_offset_to_track_sector(file.where, track, sector);
    std::uint64_t count = 0;
    for (unsigned step = 0; step < file.more + 1 && count < file.more; ++step) {
      if (track > max_track_ || sector == 0 || sector > sectors_per_track_) {
        data.problem = "a file sector is outside the disk";
        break;
      }
      const auto offset = sector_offset(track, sector);
      if (!seen.insert(offset).second) {
        data.problem = "the chain of blocks loops";
        break;
      }
      const auto bytes = source_->bytes(offset, kSector);
      if (bytes.size() != kSector) {
        data.problem = "a file sector is outside the disk";
        break;
      }
      std::array<std::uint8_t, kSector> sector_bytes{};
      if (!source_->read(offset, sector_bytes)) {
        data.bad.push_back({data.bytes.size(), 252});
      }
      data.bytes.insert(data.bytes.end(), sector_bytes.begin() + 4, sector_bytes.begin() + 256);
      ++count;
      const auto next_track = sector_bytes[0], next_sector = sector_bytes[1];
      if (next_track == 0 && next_sector == 0) {
        break;
      }
      track = next_track;
      sector = next_sector;
    }
    if (count < file.more) {
      data.problem = data.problem.empty() ? "its chain is shorter than its length" : data.problem;
    }
    if (count > file.more) {
      data.problem = data.problem.empty() ? "its chain is longer than its length" : data.problem;
    }
    if (data.bytes.size() != file.size && data.problem.empty()) {
      data.problem = "its chain is shorter than its length";
    }
    return data;
  }

private:
  [[nodiscard]] std::uint64_t sector_offset(std::uint64_t track, std::uint64_t sector) const {
    return (track * sectors_per_track_ + sector - 1) * kSector;
  }
  [[nodiscard]] bool valid_track_sector(std::uint64_t track, std::uint64_t sector) const {
    return track <= max_track_ && sector != 0 && sector <= sectors_per_track_;
  }
  [[nodiscard]] static bool printable(std::size_t at, std::size_t count, std::span<const std::uint8_t> data) {
    if (at + count > data.size()) {
      return false;
    }
    for (std::size_t i = at; i < at + count; ++i) {
      const auto c = data[i];
      if (c != 0 && c != ' ' && (c < 0x20 || c >= 0x7F)) {
        return false;
      }
    }
    return true;
  }
  [[nodiscard]] static std::string padded(std::span<const std::uint8_t> data, std::size_t at, std::size_t count,
                                          unsigned char padding) {
    std::string out;
    for (std::size_t i = at; i < at + count; ++i) {
      const auto c = data[i];
      if (c != padding && c != 0) {
        out += static_cast<char>(c);
      }
    }
    while (!out.empty() && out.back() == ' ') {
      out.pop_back();
    }
    return out;
  }
  [[nodiscard]] bool free_or_place(std::uint64_t track, std::uint64_t sector) const { // 0/0 is none
    return (track == 0 && sector == 0) || valid_track_sector(track, sector);
  }
  void sector_offset_to_track_sector(std::uint64_t offset, std::uint64_t& track, std::uint64_t& sector) const {
    if (offset >= kSector && offset % kSector == 0) {
      const auto linear_sector = offset / kSector;
      track = linear_sector / sectors_per_track_;
      sector = linear_sector % sectors_per_track_ + 1;
    }
  }

  std::shared_ptr<const Source> source_;
  std::uint64_t sectors_per_track_ = 0;
  std::uint64_t max_track_ = 0;
  std::uint64_t max_tracks_ = 0;
  std::uint64_t free_sectors_ = 0;
  std::string volume_name_;
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_flex(std::shared_ptr<const Source> source) {
  if (source->size() < 5 * kSector) {
    return nullptr;
  }
  auto files = std::make_unique<Flex>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

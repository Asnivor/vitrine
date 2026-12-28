// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>
#include <set>

// HP Logical Interchange Format: sector 0 has 8000h, a six-byte label and the directory's sector and length. Directory
// entries are 32 bytes, with a 10-byte name, a 16-bit type, a first sector, a sector length, BCD date and 8001h.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256, kEntry = 32;

std::string plain_name(std::span<const std::uint8_t> data, std::size_t at, std::size_t count) {
  std::string out;
  for (std::size_t i = at; i < at + count; ++i) {
    const auto c = data[i];
    out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ';
  }
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

class HpLif final : public FilingSystem {
public:
  explicit HpLif(std::shared_ptr<const Source> source) : source_(std::move(source)) { good_ = read_directory(); }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "HP LIF"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = source_->size() - directory_end_byte_;
    for (const std::uint64_t sector : used_sectors_) {
      if (sector * kSector >= directory_end_byte_) {
        free -= kSector;
      }
    }
    return free;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return files_; }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where, file.size);
  }
  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const std::uint64_t sectors = source_->size() / kSector;
    BlockUse use(sectors, "sector");
    use.reserve(0);
    use.reserve(directory_sector_, directory_length_);
    for (const auto& file : files_) {
      const std::uint64_t first = file.where / kSector;
      const std::uint64_t length = file.size / kSector;
      if (first + length > sectors) {
        faults.add(file.name, "it goes on past the end of the disk");
        continue;
      }
      for (std::uint64_t sector = first; sector < first + length; ++sector) {
        (void)use.claim(sector, file.name);
      }
    }
    use.note_shared(faults, false);
  }

private:
  bool bcd(std::uint8_t value) const { return (value >> 4) <= 9 && (value & 15) <= 9; }

  std::string date_of(const std::uint8_t* date) const {
    bool all_zero = true;
    for (std::size_t i = 0; i < 6; ++i) {
      all_zero = all_zero && date[i] == 0;
      if (!bcd(date[i])) {
        return {};
      }
    }
    if (all_zero) {
      return {};
    }
    const unsigned year = (date[0] >> 4) * 10 + (date[0] & 15);
    const unsigned month = (date[1] >> 4) * 10 + (date[1] & 15);
    const unsigned day = (date[2] >> 4) * 10 + (date[2] & 15);
    const unsigned hour = (date[3] >> 4) * 10 + (date[3] & 15);
    const unsigned minute = (date[4] >> 4) * 10 + (date[4] & 15);
    const unsigned second = (date[5] >> 4) * 10 + (date[5] & 15);
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 59) {
      return {};
    }
    const unsigned full_year = year >= 70 ? 1900 + year : 2000 + year;
    return std::format("{}-{:02}-{:02} {:02}:{:02}:{:02}", full_year, month, day, hour, minute, second);
  }

  std::string kind_of(std::uint32_t type) const {
    if (type == 0x0001) {
      return "text (LIF 1)";
    }
    if (type >= 0xE020 && type <= 0xE023) {
      return "HP-80 BASIC";
    }
    if (type >= 0xE010 && type <= 0xE013) {
      return "HP-80 data";
    }
    if (type >= 0xE008 && type <= 0xE00B) {
      return "HP-80 binary";
    }
    return std::format("{:04X}", type);
  }

  bool read_directory() {
    if (source_->size() < kSector || source_->size() % kSector != 0) {
      return false;
    }
    const auto header = source_->bytes(0, kSector);
    if (be16(header, 0) != 0x8000) {
      return false;
    }
    label_ = plain_name(header, 2, 6);
    const std::uint32_t directory_sector = be32(header, 8);
    const std::uint32_t medium = be16(header, 12);
    if ((medium != 0x1000 && medium != 0) || be16(header, 14) != 0) {
      return false;
    }
    const std::uint32_t directory_length = be32(header, 16);
    const std::uint64_t total = source_->size() / kSector;
    if (directory_sector == 0 || directory_length == 0 || directory_sector >= total ||
        directory_length > total - directory_sector) {
      return false;
    }

    const std::uint64_t directory_end_sector = directory_sector + directory_length;
    directory_sector_ = directory_sector;
    directory_length_ = directory_length;
    directory_end_byte_ = directory_end_sector * kSector;
    const auto directory =
        source_->bytes(directory_sector * kSector, static_cast<std::size_t>(directory_length * kSector));
    bool end = false;
    for (std::size_t at = 0; at + kEntry <= directory.size(); at += kEntry) {
      const auto entry = std::span(directory).subspan(at, kEntry);
      const std::uint32_t type = be16(entry, 10);
      if (type == 0xFFFF) {
        end = true;
        break;
      }
      if (type == 0) {
        continue;
      }
      for (std::size_t i = 0; i < 10; ++i) {
        if (entry[i] < 0x20 || entry[i] >= 0x7F) {
          return false;
        }
      }
      if (be16(entry, 26) != 0x8001) {
        return false;
      }
      const std::string name = plain_name(entry, 0, 10);
      if (name.empty()) {
        return false;
      }
      const std::uint32_t first = be32(entry, 12);
      const std::uint32_t length = be32(entry, 16);
      if (first < directory_end_sector || length == 0 || first >= total || length > total - first) {
        return false;
      }

      for (std::uint32_t sector = first; sector < first + length; ++sector) {
        used_sectors_.insert(sector);
      }

      FileEntry file;
      file.name = name;
      file.where = static_cast<std::uint64_t>(first) * kSector;
      file.size = static_cast<std::uint64_t>(length) * kSector;
      file.kind = kind_of(type);
      file.date = date_of(entry.data() + 20); // empty for none: all zero, or all nines from the HP-85
      files_.push_back(std::move(file));
    }
    return end;
  }

  std::shared_ptr<const Source> source_;
  std::vector<FileEntry> files_;
  std::set<std::uint32_t> used_sectors_;
  std::string label_;
  std::uint64_t directory_end_byte_ = 0;
  std::uint32_t directory_sector_ = 0;
  std::uint32_t directory_length_ = 0;
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_hp_lif(std::shared_ptr<const Source> source) {
  auto files = std::make_unique<HpLif>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>
#include <set>

// SpartaDOS on the Atari 8-bit, and BW-DOS and SpartaDOS X after it. Sectors count from 1; sector 1 is about the disk.
// A file is a chain of sector maps, each with the next one, the one before and the file's sectors in their order (0: a
// gap, all zeros). A folder is a file of 23-byte entries: what it is, its first map, its length, name, date and time;
// the first is the folder's own, with the length of the folder.

namespace vitrine::media {
namespace {

constexpr std::size_t kEntry = 23;

class SpartaDos : public FilingSystem {
public:
  SpartaDos(std::shared_ptr<const Source> source, std::size_t sector)
      : source_(std::move(source)), sector_(sector), boot_(source_->bytes(0, 128)) {}

  [[nodiscard]] bool plausible() const {
    const auto total = le16(boot_, 11);
    const auto version = boot_[32];
    const std::size_t size = boot_[31] == 0 ? 256 : boot_[31] == 1 ? 512 : boot_[31];
    if (boot_[7] != 0x80 || (version != 0x11 && version != 0x20 && version != 0x21) || size != sector_ || total == 0 ||
        le16(boot_, 13) > total) {
      return false;
    }
    const auto top = folder(le16(boot_, 9));
    return top.size() >= kEntry && (top[0] & 0x20) != 0;
  }

  [[nodiscard]] std::string name() const override {
    return boot_[32] == 0x11 ? "SpartaDOS 1" : boot_[32] == 0x21 ? "SpartaDOS (version 2.1)" : "SpartaDOS";
  }
  [[nodiscard]] std::string label() const override {
    return boot_[32] == 0x11 ? std::string{} : text(std::span(boot_).subspan(22, 8));
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return std::uint64_t{le16(boot_, 13)} * sector_;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* in) const override {
    std::vector<FileEntry> out;
    const auto d = folder(in != nullptr ? in->where : le16(boot_, 9));
    for (std::size_t at = kEntry; at + kEntry <= d.size(); at += kEntry) {
      const auto e = std::span(d).subspan(at, kEntry);
      if (e[0] == 0) {
        break;
      }
      if ((e[0] & 0x08) == 0 || (e[0] & 0x10) != 0) {
        continue; // erased
      }
      FileEntry f;
      f.name = text(e.subspan(6, 8));
      if (const auto extension = text(e.subspan(14, 3)); !extension.empty()) {
        f.name += "." + extension;
      }
      f.folder = (e[0] & 0x20) != 0;
      f.size = f.folder ? 0 : length(e);
      f.where = le16(e, 1);
      f.attributes = (e[0] & 1) != 0 ? "protected" : "";
      if ((e[0] & 2) != 0) {
        f.attributes += f.attributes.empty() ? "hidden" : ", hidden";
      }
      if (e[17] >= 1 && e[17] <= 31 && e[18] >= 1 && e[18] <= 12 && e[19] < 100 && e[20] < 24 && e[21] < 60 &&
          e[22] < 60) {
        f.date = std::format("{}-{:02}-{:02} {:02}:{:02}:{:02}", e[19] + (e[19] < 78 ? 2000 : 1900), e[18], e[17],
                             e[20], e[21], e[22]);
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override { return chain(file.where, file.size); }

private:
  [[nodiscard]] static std::uint64_t length(std::span<const std::uint8_t> e) {
    return le16(e, 3) | std::uint64_t{e[5]} << 16;
  }
  [[nodiscard]] static std::string text(std::span<const std::uint8_t> from) {
    std::string out;
    for (const auto c : from) {
      const auto plain = static_cast<std::uint8_t>(c & 0x7F); // some disks' names are in inverse video
      out += plain >= 0x20 && plain < 0x7F ? std::string(1, static_cast<char>(plain)) : std::format("{{{:02X}}}", c);
    }
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
  }

  // A folder's entries. Its own first entry has its length.
  [[nodiscard]] std::vector<std::uint8_t> folder(std::uint64_t map) const {
    const auto first = chain(map, kEntry).bytes;
    return first.size() < kEntry ? std::vector<std::uint8_t>{}
                                 : chain(map, std::max<std::uint64_t>(length(first), kEntry)).bytes;
  }

  [[nodiscard]] FileData chain(std::uint64_t map, std::uint64_t size) const {
    FileData out;
    std::set<std::uint64_t> seen;
    while (out.bytes.size() < size) {
      if (map == 0) {
        out.problem = "its list of sectors is shorter than it is";
        break;
      }
      std::vector<std::uint8_t> sectors(sector_);
      if (!seen.insert(map).second || !source_->read((map - 1) * sector_, sectors)) {
        out.problem = seen.contains(map) && seen.size() > 1 ? "its list of sectors can't be followed"
                                                            : "its list of sectors can't be read";
        break;
      }
      for (std::size_t at = 4; at + 2 <= sector_ && out.bytes.size() < size; at += 2) {
        const std::uint64_t n = le16(sectors, at);
        const auto from = out.bytes.size();
        const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(sector_, size - from));
        out.bytes.resize(from + count);
        if (n != 0 && !source_->read((n - 1) * sector_, std::span(out.bytes).subspan(from))) {
          out.bad.push_back({from, count});
        }
      }
      map = le16(sectors, 0);
    }
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::size_t sector_;
  std::vector<std::uint8_t> boot_;
};

} // namespace

std::unique_ptr<FilingSystem> open_sparta_dos(std::shared_ptr<const Source> source, std::size_t sector) {
  if (sector < 128 || source->size() < 16 * sector) {
    return nullptr;
  }
  auto files = std::make_unique<SpartaDos>(std::move(source), sector);
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

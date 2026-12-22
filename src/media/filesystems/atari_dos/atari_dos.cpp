// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>
#include <set>

// Atari DOS 2, 2.5 and MyDOS, on an Atari 8-bit's disk: a directory of eight sectors from 361, and files whose every
// sector ends with the number of the next. From the Atari DOS 2.0S source listing in Inside Atari DOS (Wilkinson) and
// MyDOS's own manual for its folders.

namespace vitrine::media {
namespace {

constexpr std::uint64_t kDirectory = 361;

class AtariDos : public FilingSystem {
public:
  AtariDos(std::shared_ptr<const Source> source, std::size_t sector)
      : source_(std::move(source)), sector_(sector), count_(source_->size() / sector) {}

  [[nodiscard]] bool plausible() const {
    if (count_ < 720) {
      return false;
    }
    const auto map = sector(360);
    if (map[0] == 0 || le16(map, 1) > count_ || le16(map, 1) == 0 || le16(map, 3) > le16(map, 1)) {
      return false;
    }
    bool ended = false, any = false;
    for (int n = 0; n < 64; ++n) {
      const auto e = entry(kDirectory, n);
      if (e[0] == 0) {
        ended = true;
        continue;
      }
      const auto start = le16(e, 3);
      if (ended && (e[0] & 0x80) == 0) {
        return false;
      }
      if ((e[0] & 0x80) == 0) {
        if (start == 0 || start > count_ || e[5] < 0x20 || e[5] > 0x7E) {
          return false;
        }
        any = true;
      }
    }
    return any;
  }

  [[nodiscard]] std::string name() const override { return "Atari DOS 2"; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return std::uint64_t{le16(sector(360), 3)} * (sector_ - 3);
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    std::vector<FileEntry> out;
    for (int n = 0; n < 64; ++n) {
      const auto e = entry(folder == nullptr ? kDirectory : folder->where, n);
      if (e[0] == 0) {
        break;
      }
      if ((e[0] & 0x80) != 0 || (e[0] & 0x50) == 0) {
        continue; // deleted, or never finished
      }
      FileEntry f;
      f.name = part(std::span(e).subspan(5, 8));
      if (const auto extension = part(std::span(e).subspan(13, 3)); !extension.empty()) {
        f.name += "." + extension;
      }
      f.folder = (e[0] & 0x10) != 0;
      f.where = le16(e, 3);
      f.attributes = (e[0] & 0x20) != 0 ? "locked" : "";
      // MyDOS uses the six bits of a file's number for more sectors when the file says so
      f.more = (e[0] & 4) != 0 ? kNoNumber : static_cast<std::uint64_t>(n);
      if (!f.folder) {
        const auto data = read(f);
        f.size = data.bytes.size();
        if (data.bytes.size() >= 6 && le16(data.bytes, 0) == 0xFFFF) {
          f.kind = std::format("program ${:04X}", le16(data.bytes, 2));
        }
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    std::set<std::uint64_t> seen;
    for (auto at = file.where; at != 0;) {
      if (at > count_ || !seen.insert(at).second) {
        data.problem = at > count_ ? "its chain of sectors leads off the disk" : "its chain of sectors loops";
        break;
      }
      std::vector<std::uint8_t> s(sector_);
      if (!source_->read((at - 1) * sector_, s)) {
        data.bad.push_back({data.bytes.size(), sector_ - 3});
      }
      const auto last = std::span(s).last(3);
      if (file.more != kNoNumber && last[0] >> 2 != static_cast<int>(file.more)) {
        data.problem = "a sector in its chain belongs to another file";
        break;
      }
      const std::size_t used = sector_ == 128 ? last[2] & 0x7Fu : last[2];
      data.bytes.insert(data.bytes.end(), s.begin(),
                        s.begin() + static_cast<std::ptrdiff_t>(std::min(used, sector_ - 3)));
      at = static_cast<std::uint64_t>(file.more == kNoNumber ? last[0] : last[0] & 3) << 8 | last[1];
    }
    return data;
  }

private:
  static constexpr std::uint64_t kNoNumber = 64;

  [[nodiscard]] std::vector<std::uint8_t> sector(std::uint64_t number) const {
    return source_->bytes((number - 1) * sector_, sector_);
  }
  // A double-density disk's directory uses only half of each sector.
  [[nodiscard]] std::vector<std::uint8_t> entry(std::uint64_t directory, int n) const {
    return source_->bytes(
        (directory - 1 + static_cast<std::uint64_t>(n / 8)) * sector_ + static_cast<std::uint64_t>(n % 8) * 16, 16);
  }
  [[nodiscard]] static std::string part(std::span<const std::uint8_t> name) {
    std::string s;
    for (const auto c : name) {
      s += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
    }
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  }

  std::shared_ptr<const Source> source_;
  std::size_t sector_;
  std::uint64_t count_;
};

} // namespace

std::unique_ptr<FilingSystem> open_atari_dos(std::shared_ptr<const Source> source, std::size_t sector) {
  auto files = std::make_unique<AtariDos>(std::move(source), sector);
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

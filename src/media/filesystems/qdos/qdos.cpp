// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <map>
#include <utility>

// The Sinclair QL's files: QDOS's and SMSQ/E's floppies ("QL5A", "QL5B") and microdrive cartridges. A file is a number,
// and its blocks are wherever the map says that number is; file 0 is the directory, an entry of 64 bytes for each file
// in order of number. A file starts with a copy of its entry. From the QL's Technical Guide and the disks themselves.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 512;
constexpr std::size_t kEntry = 64;
constexpr unsigned kFree = 0xFD;
constexpr std::uint8_t kFolder = 0xFF;

unsigned be16(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 2 <= d.size() ? static_cast<unsigned>(d[at]) << 8 | d[at + 1] : 0;
}

std::string text(std::span<const std::uint8_t> bytes) {
  std::string s;
  for (const auto c : bytes) {
    s += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
  }
  s.erase(s.find_last_not_of(' ') + 1);
  return s;
}

class Qdos : public FilingSystem {
public:
  explicit Qdos(std::shared_ptr<const Source> source) : source_(std::move(source)) {}

  bool open_floppy() {
    const auto h = source_->bytes(0, 96);
    const std::string_view mark(reinterpret_cast<const char*>(h.data()), 4);
    if (mark != "QL5A" && mark != "QL5B") {
      return false;
    }
    const std::uint64_t total = be16(h, 24), track = be16(h, 26), cylinder = be16(h, 28), group = be16(h, 32),
                        skew = be16(h, 38);
    if (total == 0 || track == 0 || cylinder < track || cylinder > 2 * track || group == 0 ||
        total * kSector > source_->size()) {
      return false;
    }
    // The order of a cylinder's sectors: bit 7 is the side, the rest the sector, and each cylinder starts `skew` later.
    const auto order = source_->bytes(40, static_cast<std::size_t>(cylinder));
    const auto place = [&](std::uint64_t sector) {
      const auto c = sector / cylinder;
      const auto o = order[static_cast<std::size_t>(sector % cylinder)];
      return (c * cylinder + ((o & 0x80) != 0 ? track : 0) + ((o & 0x7F) + c * skew) % track) * kSector;
    };
    std::vector<std::uint8_t> map;
    const auto groups = total / group;
    for (std::uint64_t s = 0; s * kSector < 96 + groups * 3; ++s) {
      const auto part = source_->bytes(place(s), kSector);
      map.insert(map.end(), part.begin(), part.end());
    }
    for (std::uint64_t g = 0; g < groups; ++g) {
      const auto at = static_cast<std::size_t>(96 + g * 3);
      const unsigned file = static_cast<unsigned>(map[at]) << 4 | map[at + 1] >> 4;
      const unsigned block = (map[at + 1] & 15u) << 8 | map[at + 2];
      if (file >> 4 == kFree) {
        free_ += group * kSector;
        continue;
      }
      for (std::uint64_t s = 0; s < group; ++s) {
        blocks_[{file, block * group + s}] = place(g * group + s);
      }
    }
    label_ = text(std::span(h).subspan(4, 10));
    directory_size_ = be16(h, 34) * kSector + be16(h, 36);
    name_ = mark == "QL5A" ? "QDOS" : "QDOS (high density)";
    return true;
  }

  // A cartridge as QLAY's image has it: each sector's header, its block's header, and its data.
  bool open_cartridge() {
    constexpr std::size_t kLength = 686, kHeader = 12, kBlock = 40, kData = 52;
    if (source_->size() % kLength != 0) {
      return false;
    }
    const auto image = source_->bytes(0, static_cast<std::size_t>(source_->size()));
    for (std::size_t at = 0; at < image.size(); at += kLength) {
      const auto s = std::span(image).subspan(at, kLength);
      const auto synchronised = [&](std::size_t there) { return s[there - 2] == 0xFF && s[there - 1] == 0xFF; };
      if (!synchronised(kHeader) || s[kHeader] != 0xFF || !synchronised(kBlock) || !synchronised(kData)) {
        continue; // never formatted
      }
      if (label_.empty()) {
        label_ = text(s.subspan(kHeader + 2, 10));
      }
      if (s[kBlock] == kFree) {
        free_ += kSector;
      } else {
        blocks_.try_emplace({s[kBlock], s[kBlock + 1]}, at + kData);
      }
    }
    // the directory's own entry has its length
    const auto first = blocks_.find({0u, 0u});
    if (first == blocks_.end()) {
      return false;
    }
    directory_size_ = be32(source_->bytes(first->second, 4), 0);
    name_ = "QDOS (microdrive)";
    return true;
  }

  [[nodiscard]] std::string name() const override { return name_; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_; }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    const auto d = blocks(folder != nullptr ? static_cast<unsigned>(folder->where) : 0,
                          folder != nullptr ? folder->size + kEntry : directory_size_);
    const auto parent = folder != nullptr ? folder->comment : std::string();
    std::vector<FileEntry> out;
    for (std::size_t at = kEntry; at + kEntry <= d.bytes.size(); at += kEntry) {
      const auto e = std::span(d.bytes).subspan(at, kEntry);
      const auto size = be32(e, 0);
      const auto letters = be16(e, 14);
      if (size < kEntry || letters == 0 || letters > 36) {
        continue; // deleted
      }
      FileEntry f;
      const auto whole = text(e.subspan(16, letters));
      // in a folder the names have the folder's before them
      f.name = !parent.empty() && whole.starts_with(parent) ? whole.substr(parent.size()) : whole;
      f.folder = e[5] == kFolder;
      f.size = size - kEntry;
      const auto number = be16(e, 58); // SMSQ/E's; older disks go by the entry's place
      f.where = folder != nullptr || (f.folder && number != 0) ? number : at / kEntry;
      if (f.folder) {
        f.comment = whole + "_";
      } else if (e[5] == 1) {
        f.kind = std::format("program, data space {}", be32(e, 6));
      } else if (e[5] == 2) {
        f.kind = "relocatable";
      }
      if (const auto seconds = be32(e, 52); seconds != 0) {
        using namespace std::chrono;
        const auto when = sys_days(year(1961) / 1 / 1) + std::chrono::seconds(seconds);
        f.date = std::format("{:%Y-%m-%d %H:%M:%S}", when);
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    auto out = blocks(static_cast<unsigned>(file.where), file.size + kEntry);
    out.bytes.erase(out.bytes.begin(), out.bytes.begin() + kEntry);
    std::erase_if(out.bad, [](const Range& r) { return r.offset + r.length <= kEntry; });
    for (auto& r : out.bad) {
      const auto cut = r.offset < kEntry ? kEntry - r.offset : 0;
      r.offset = r.offset + cut - kEntry;
      r.length -= cut;
    }
    return out;
  }

private:
  [[nodiscard]] FileData blocks(unsigned file, std::uint64_t size) const {
    FileData out;
    size = std::min<std::uint64_t>(size, source_->size());
    out.bytes.resize(static_cast<std::size_t>(size));
    for (std::uint64_t at = 0; at < size; at += kSector) {
      const auto part = std::span(out.bytes)
                            .subspan(static_cast<std::size_t>(at))
                            .first(static_cast<std::size_t>(std::min<std::uint64_t>(kSector, size - at)));
      const auto there = blocks_.find({file, at / kSector});
      if (there == blocks_.end()) {
        out.problem = "a block of it isn't there";
      }
      if (there == blocks_.end() || !source_->read(there->second, part)) {
        out.bad.push_back({at, part.size()});
      }
    }
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::map<std::pair<unsigned, std::uint64_t>, std::uint64_t> blocks_; // a file's number and its sector: the place
  std::string name_, label_;
  std::uint64_t directory_size_ = 0;
  std::uint64_t free_ = 0;
};

} // namespace

std::unique_ptr<FilingSystem> open_qdos(std::shared_ptr<const Source> source) {
  auto files = std::make_unique<Qdos>(std::move(source));
  return files->open_floppy() ? std::move(files) : nullptr;
}

std::unique_ptr<FilingSystem> open_ql_cartridge(std::shared_ptr<const Source> source) {
  auto files = std::make_unique<Qdos>(std::move(source));
  return files->open_cartridge() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

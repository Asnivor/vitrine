// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>

// The filing system of Miles Gordon's disk interfaces, the DISCiPLE and +D, and of the SAM Coupé's SAMDOS and
// MasterDOS: ten sectors of 512 bytes a track, a directory of 80 files on the first side's first four tracks, and each
// file a chain of sectors that end in the next one's track and number.

namespace vitrine::media {
namespace {

constexpr std::uint64_t kTrack = 10 * 512;

class Mgt : public FilingSystem {
public:
  // `by_side`: the image has the whole of side 0, then side 1 (an .img), not the two by turns.
  Mgt(std::shared_ptr<const Source> source, bool by_side) : source_(std::move(source)), by_side_(by_side) {
    tracks_ = static_cast<int>(source_->size() / kTrack / 2);
    for (int i = 0; i < 80; ++i) {
      const auto e = source_->bytes(at(i / 20, i / 2 % 10 + 1) + (i % 2) * 256u, 256);
      entries_.push_back(e);
      const int type = e[0] & 0x3F;
      if (type == 0) {
        continue;
      }
      const bool printable =
          std::all_of(e.begin() + 1, e.begin() + 11, [](std::uint8_t c) { return c >= 0x20 && c < 0x80; });
      const unsigned sectors = static_cast<unsigned>(e[11]) << 8 | e[12];
      (type <= 32 && printable && sectors > 0 && sectors <= 1560 && valid(e[13], e[14]) ? good_ : bad_) += 1;
    }
  }

  // How well its directory makes sense; below 1, not at all.
  [[nodiscard]] int score() const { return good_ - 4 * bad_; }

  [[nodiscard]] std::string name() const override {
    return std::ranges::any_of(entries_, [](const auto& e) { return (e[0] & 0x3F) >= 16; }) ? "SAM DOS"
                                                                                            : "+D or DISCiPLE";
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    int used = 40;
    for (const auto& e : entries_) {
      used += (e[0] & 0x3F) != 0 ? e[11] << 8 | e[12] : 0;
    }
    return static_cast<std::uint64_t>(std::max(tracks_ * 20 - used, 0)) * 510;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
      const auto& e = entries_[i];
      const int type = e[0] & 0x3F;
      if (type == 0 || !valid(e[13], e[14])) {
        continue;
      }
      FileEntry f;
      f.name.assign(e.begin() + 1, e.begin() + 11);
      f.name.erase(f.name.find_last_not_of(' ') + 1);
      f.where = i;
      f.attributes = (e[0] & 0x80) != 0 ? "hidden" : "";
      if ((e[0] & 0x40) != 0) {
        f.attributes += f.attributes.empty() ? "protected" : ", protected";
      }
      static constexpr std::array<const char*, 21> kKinds = {"",
                                                             "BASIC",
                                                             "number array",
                                                             "character array",
                                                             "CODE",
                                                             "48K snapshot",
                                                             "Microdrive",
                                                             "SCREEN$",
                                                             "special",
                                                             "128K snapshot",
                                                             "Opentype",
                                                             "execute",
                                                             "UNI-DOS folder (not opened)",
                                                             "",
                                                             "",
                                                             "",
                                                             "SAM BASIC",
                                                             "SAM number array",
                                                             "SAM string array",
                                                             "SAM CODE",
                                                             "SAM SCREEN$"};
      f.kind = type < static_cast<int>(kKinds.size()) ? kKinds[static_cast<std::size_t>(type)] : "";
      if (f.kind.empty()) {
        f.kind = std::format("type {}", type);
      }
      const std::uint64_t room = static_cast<std::uint64_t>(e[11] << 8 | e[12]) * 510;
      f.size = room;
      if (type == 5) {
        f.size = 49152;
      } else if (type == 9) {
        f.size = 131073; // the paging byte first
      } else if (type == 10 || type == 8) {
        f.size = room;
      } else if (type >= 16 && type <= 20) {
        f.size = std::uint64_t{e[239]} * 16384 + (le16(e, 240) & 0x3FFF);
        f.more = 9; // a header before the contents
      } else if (type <= 7) {
        f.size = le16(e, 212);
        f.more = type == 6 ? 0 : 9;
        if (type == 4) {
          f.kind += std::format(" {},{}", le16(e, 214), le16(e, 212));
        } else if (type == 1 && le16(e, 218) < 10000) {
          f.kind += std::format(" LINE {}", le16(e, 218));
        }
      }
      if (f.size + f.more > room || f.size == 0) {
        f.size = room; // it doesn't say, or can't be right: all its sectors, whole
        f.more = 0;
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    if (file.where >= entries_.size()) {
      return data;
    }
    const auto& e = entries_[static_cast<std::size_t>(file.where)];
    const std::uint64_t wanted = file.size + file.more;
    int track = e[13], sector = e[14];
    std::set<int> seen;
    std::array<std::uint8_t, 512> s;
    while (data.bytes.size() < wanted && (track != 0 || sector != 0)) {
      if (!valid(track, sector)) {
        data.problem = "its chain of sectors is broken";
        break;
      }
      if (!seen.insert(track * 16 + sector).second) {
        data.problem = "its chain of sectors loops";
        break;
      }
      if (!source_->read(at(track, sector), s)) {
        data.bad.push_back({data.bytes.size(), 510});
      }
      data.bytes.insert(data.bytes.end(), s.begin(), s.begin() + 510);
      track = s[510];
      sector = s[511];
    }
    if (data.problem.empty() && data.bytes.size() < wanted) {
      data.problem = "its chain of sectors ends before its length";
    }
    data.bytes.resize(std::min<std::size_t>(data.bytes.size(), static_cast<std::size_t>(wanted)));
    const auto header = std::min<std::size_t>(data.bytes.size(), static_cast<std::size_t>(file.more));
    data.bytes.erase(data.bytes.begin(), data.bytes.begin() + static_cast<std::ptrdiff_t>(header));
    for (auto& b : data.bad) {
      const auto cut = std::min<std::uint64_t>(b.offset, header);
      b = {b.offset - cut, b.length - (header - cut)};
    }
    return data;
  }

private:
  [[nodiscard]] bool valid(int track, int sector) const {
    return (track & 0x7F) < tracks_ && sector >= 1 && sector <= 10 && track != 0;
  }
  // Bit 7 of a track's number is the side.
  [[nodiscard]] std::uint64_t at(int track, int sector) const {
    const int side = track >> 7 & 1, cylinder = track & 0x7F;
    const int place = by_side_ ? side * tracks_ + cylinder : cylinder * 2 + side;
    return static_cast<std::uint64_t>(place) * kTrack + static_cast<std::uint64_t>(sector - 1) * 512;
  }

  std::shared_ptr<const Source> source_;
  bool by_side_;
  int tracks_ = 0, good_ = 0, bad_ = 0;
  std::vector<std::vector<std::uint8_t>> entries_;
};

} // namespace

std::unique_ptr<FilingSystem> open_mgt(std::shared_ptr<const Source> source, bool known) {
  if (source->size() < 40 * 2 * kTrack || source->size() > 90 * 2 * kTrack || source->size() % kTrack != 0) {
    return nullptr;
  }
  auto turns = std::make_unique<Mgt>(source, false);
  auto sides = std::make_unique<Mgt>(source, true);
  auto& best = sides->score() > turns->score() ? sides : turns;
  return best->score() >= (known ? 0 : 1) ? std::move(best) : nullptr;
}

} // namespace vitrine::media

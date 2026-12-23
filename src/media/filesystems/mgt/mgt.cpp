// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <optional>
#include <set>
#include <stdexcept>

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
      if (f.size + f.more > room || (f.size == 0 && room > 510)) {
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

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, {});
    const bool sam = this->name() == "SAM DOS";
    std::size_t n = 0;
    while (n < entries_.size() && (entries_[n][0] & 0x3F) != 0) {
      ++n;
    }
    if (n == entries_.size()) {
      throw std::runtime_error("the disk holds 80 files, and it has them");
    }
    if (file.bytes.size() > (sam ? 512u * 1024 : 65535u)) {
      throw std::runtime_error("it is too large for a file of this machine's");
    }
    const auto length = static_cast<unsigned>(file.bytes.size());
    unsigned start = 32768, line = 0xFFFF;
    const bool basic = !sam && file.kind.starts_with("BASIC");
    if (basic) {
      start = 23755;
      (void)std::sscanf(file.kind.c_str(), "BASIC LINE %u", &line);
    } else if (!sam) {
      (void)std::sscanf(file.kind.c_str(), "CODE %u", &start);
    }
    std::array<std::uint8_t, 256> e{};
    e[0] = sam ? 19 : basic ? 1 : 4;
    std::ranges::copy(name, e.begin() + 1);
    std::vector<std::uint8_t> bytes(9); // the header before the contents
    if (sam) {
      bytes[0] = 19;
      put16(bytes, 1, length & 0x3FFF);
      put16(bytes, 3, 0x8000);
      bytes[7] = static_cast<std::uint8_t>(length >> 14);
      bytes[8] = 1; // from page 1: 32768
      e[236] = 1;
      put16(e, 237, 0x8000);
      e[239] = bytes[7];
      put16(e, 240, length & 0x3FFF);
      e[242] = 0xFF; // it doesn't run by itself
      put16(e, 243, 0xFFFF);
    } else {
      bytes[0] = basic ? 0 : 3;
      put16(bytes, 1, length);
      put16(bytes, 3, start);
      put16(bytes, 5, basic ? length : 0xFFFF);
      put16(bytes, 7, basic ? line : 0xFFFF);
      std::ranges::copy(bytes, e.begin() + 211);
    }
    bytes.insert(bytes.end(), file.bytes.begin(), file.bytes.end());

    std::vector<bool> used(1600);
    for (const auto& other : entries_) {
      for (std::size_t bit = 0; (other[0] & 0x3F) != 0 && bit < 195 * 8; ++bit) {
        used[bit] = used[bit] || (other[15 + bit / 8] >> (bit % 8) & 1) != 0;
      }
    }
    // tracks 4 on of the first side, then all of the second
    const auto place = [&](std::size_t bit) {
      const int track = static_cast<int>(bit / 10) + 4;
      return std::pair{track < 80 ? track : track - 80 + 128, static_cast<int>(bit % 10) + 1};
    };
    std::vector<std::size_t> chain;
    const auto need = (bytes.size() + 509) / 510;
    for (std::size_t bit = 0; bit < 195 * 8 && chain.size() < need; ++bit) {
      if (!used[bit] && valid(place(bit).first, 1)) {
        chain.push_back(bit);
        e[15 + bit / 8] = static_cast<std::uint8_t>(e[15 + bit / 8] | 1 << (bit % 8));
      }
    }
    if (chain.size() < need) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    e[11] = static_cast<std::uint8_t>(need >> 8);
    e[12] = static_cast<std::uint8_t>(need);
    e[13] = static_cast<std::uint8_t>(place(chain[0]).first);
    e[14] = static_cast<std::uint8_t>(place(chain[0]).second);
    for (std::size_t i = 0; i < need; ++i) {
      std::array<std::uint8_t, 512> s{};
      std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(i * 510),
                  std::min<std::size_t>(510, bytes.size() - i * 510), s.begin());
      if (i + 1 < need) {
        const auto [track, sector] = place(chain[i + 1]);
        s[510] = static_cast<std::uint8_t>(track);
        s[511] = static_cast<std::uint8_t>(sector);
      }
      const auto [track, sector] = place(chain[i]);
      disk.write(*source_, at(track, sector), s);
    }
    disk.write(*source_, entry_at(n), e);
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    disk.write(*source_, entry_at(static_cast<std::size_t>(file.where)), std::array<std::uint8_t, 1>{0});
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(wanted, file.name);
    disk.write(*source_, entry_at(static_cast<std::size_t>(file.where)) + 1, name);
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  // Each file has a map of its own sectors; what is free is what no file's map has.
  void check(Faults& faults) const override {
    BlockUse use(source_->size() / 512, "sector");
    for (int track = 0; track < 4; ++track) {
      use.reserve(at(track, 1) / 512, 10);
    }
    for (std::size_t n = 0; n < entries_.size(); ++n) {
      const auto& e = entries_[n];
      const int type = e[0] & 0x3F;
      constexpr int kUniDosFolder = 12, kLastKnown = 20;
      if (type == 0 || type > kLastKnown) {
        continue;
      }
      std::string path(e.begin() + 1, e.begin() + 11);
      path.erase(path.find_last_not_of(' ') + 1);
      if (type == kUniDosFolder) {
        (void)faults.add_minor(path, "it is a folder of UNI-DOS's, which can't be looked into yet", {});
        continue;
      }
      check_file(faults, use, n, e, path);
    }
    use.note_shared(faults, true);
  }

private:
  static constexpr std::size_t kMap = 15, kMapBytes = 195; // in an entry: a bit for each sector from track 4 on

  void check_file(Faults& faults, BlockUse& use, std::size_t n, const std::vector<std::uint8_t>& e,
                  const std::string& path) const {
    const std::size_t said = static_cast<std::size_t>(e[11]) << 8 | e[12];
    int track = e[13], sector = e[14];
    std::set<int> seen;
    std::array<std::uint8_t, kMapBytes> map{};
    while ((track != 0 || sector != 0) && seen.size() < said) {
      if (!valid(track, sector) || !seen.insert(track * 16 + sector).second) {
        faults.add(path, valid(track, sector) ? "its chain of sectors loops" : "its chain of sectors is broken");
        return;
      }
      const auto place = at(track, sector);
      (void)use.claim(place / 512, path);
      const int bit = ((track & 0x7F) + (track > 127 ? 80 : 0) - 4) * 10 + sector - 1;
      if (bit >= 0 && static_cast<std::size_t>(bit) < kMapBytes * 8) {
        auto& b = map[static_cast<std::size_t>(bit) / 8];
        b = static_cast<std::uint8_t>(b | 1 << (bit % 8));
      }
      const auto link = source_->bytes(place + 510, 2);
      track = link[0];
      sector = link[1];
    }
    if (seen.size() != said &&
        faults.add(path, std::format("it says it has {} but has {}", use.count(said), use.count(seen.size())),
                   "the number is put right")) {
      faults.disk().write(
          *source_, entry_at(n) + 11,
          std::array{static_cast<std::uint8_t>(seen.size() >> 8), static_cast<std::uint8_t>(seen.size())});
    }
    if (!std::equal(map.begin(), map.end(), e.begin() + kMap) &&
        faults.add(path, "its map of its sectors isn't right: a new file could be saved over it", "it is made anew")) {
      faults.disk().write(*source_, entry_at(n) + kMap, map);
    }
  }

  using Name = std::array<std::uint8_t, 10>;

  static void put16(std::span<std::uint8_t> d, std::size_t at, unsigned v) {
    d[at] = static_cast<std::uint8_t>(v);
    d[at + 1] = static_cast<std::uint8_t>(v >> 8);
  }
  [[nodiscard]] std::uint64_t entry_at(std::size_t n) const {
    const auto i = static_cast<int>(n);
    return at(i / 20, i / 2 % 10 + 1) + (n % 2) * 256u;
  }
  [[nodiscard]] static std::string shown(const Name& name) {
    std::string s(name.begin(), name.end());
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  }
  [[nodiscard]] Name new_name(std::string_view wanted, std::string_view but) const {
    const auto plain = plain_letters(wanted, "\"");
    if (plain.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    Name name{};
    name.fill(' ');
    std::copy_n(plain.begin(), std::min<std::size_t>(plain.size(), 10), name.begin());
    for (const auto& f : list(nullptr)) {
      if (upper(f.name) == upper(shown(name)) && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }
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

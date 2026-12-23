// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <set>
#include <stdexcept>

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
    return any || (map[0] == 2 && le16(map, 1) == le16(map, 3)); // a formatted one, with nothing on it yet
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

  // MyDOS's larger maps of free sectors are another matter.
  [[nodiscard]] bool can_change() const override { return sector(360)[0] <= 2 && le16(sector(360), 1) <= 1010; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name);
    int n = 0;
    while (n < 64 && entry(kDirectory, n)[0] != 0 && (entry(kDirectory, n)[0] & 0x80) == 0) {
      ++n;
    }
    if (n == 64) {
      throw std::runtime_error("the disk holds 64 files, and it has them");
    }
    auto map = sector(360);
    const std::size_t part = sector_ - 3;
    const auto need = std::max<std::size_t>(1, (file.bytes.size() + part - 1) / part);
    std::vector<unsigned> chain;
    for (unsigned s = 1; s < 720 && chain.size() < need; ++s) {
      if ((map[10 + s / 8] >> (7 - s % 8) & 1) != 0) {
        map[10 + s / 8] = static_cast<std::uint8_t>(map[10 + s / 8] & ~(0x80 >> (s % 8)));
        chain.push_back(s);
      }
    }
    if (chain.size() < need) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    for (std::size_t i = 0; i < need; ++i) {
      std::vector<std::uint8_t> s(sector_);
      const auto count = std::min(part, file.bytes.size() - i * part);
      std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(i * part), count, s.begin());
      const auto next = i + 1 < need ? chain[i + 1] : 0;
      s[sector_ - 3] = static_cast<std::uint8_t>(static_cast<unsigned>(n) << 2 | next >> 8);
      s[sector_ - 2] = static_cast<std::uint8_t>(next);
      s[sector_ - 1] = static_cast<std::uint8_t>(count);
      disk.write(*source_, (chain[i] - 1ull) * sector_, s);
    }
    std::array<std::uint8_t, 16> e{};
    e[0] = 0x42; // in use, and DOS 2's
    e[1] = static_cast<std::uint8_t>(need);
    e[2] = static_cast<std::uint8_t>(need >> 8);
    e[3] = static_cast<std::uint8_t>(chain[0]);
    e[4] = static_cast<std::uint8_t>(chain[0] >> 8);
    std::ranges::copy(name, e.begin() + 5);
    disk.write(*source_, entry_at(n), e);
    save_map(disk, map, -static_cast<int>(need));
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto n = find(file);
    auto map = sector(360);
    int freed = 0;
    std::set<std::uint64_t> seen;
    for (auto at = file.where; at != 0 && at <= count_ && seen.insert(at).second;) {
      const auto s = sector(at);
      const auto last = std::span(s).last(3);
      if (file.more != kNoNumber && last[0] >> 2 != static_cast<int>(file.more)) {
        break; // another file's
      }
      if (at >= 720) {
        throw std::runtime_error(
            "it reaches into the part of the disk only DOS 2.5 knows, which the tool can't change");
      }
      map[10 + at / 8] = static_cast<std::uint8_t>(map[10 + at / 8] | 0x80 >> (at % 8));
      ++freed;
      at = static_cast<std::uint64_t>(file.more == kNoNumber ? last[0] : last[0] & 3) << 8 | last[1];
    }
    disk.write(*source_, entry_at(n), std::array<std::uint8_t, 1>{0x80});
    save_map(disk, map, freed);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    if (wanted == file.name) {
      return file.name;
    }
    const auto name = new_name(wanted);
    disk.write(*source_, entry_at(find(file)) + 5, name);
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(count_ + 1, "sector");
    use.reserve(0, 4);   // there is no sector 0; three to start from
    use.reserve(360, 9); // the map and the directory
    use.reserve(720);    // no file can have it
    check_folder(faults, use, nullptr, "", 0);
    use.note_shared(faults, can_change());
    if (faults.mended() || !can_change()) {
      return;
    }
    auto map = sector(360);
    const auto is_free = [&](std::uint64_t s) {
      return (map[10 + static_cast<std::size_t>(s) / 8] >> (7 - s % 8) & 1) != 0;
    };
    constexpr std::uint64_t kMapped = 720;
    std::uint64_t free = 0;
    for (std::uint64_t s = 0; s < kMapped; ++s) {
      free += is_free(s) ? 1 : 0;
    }
    bool write = use.compare_map(faults, 0, kMapped, is_free);
    if (free != le16(map, 3)) {
      write = faults.add({}, std::format("it says {} are free, but its map has {}", use.count(le16(map, 3)), free),
                         "they are counted again") ||
              write;
    }
    if (!write) {
      return;
    }
    free = 0;
    for (std::uint64_t s = 0; s < kMapped; ++s) {
      auto& b = map[10 + static_cast<std::size_t>(s) / 8];
      const int bit = 0x80 >> (s % 8);
      b = static_cast<std::uint8_t>(use.taken(s) ? b & ~bit : b | bit);
      free += use.taken(s) ? 0 : 1;
    }
    map[3] = static_cast<std::uint8_t>(free);
    map[4] = static_cast<std::uint8_t>(free >> 8);
    faults.disk().write(*source_, 359ull * sector_, map);
  }

private:
  void check_folder(Faults& faults, BlockUse& use, const FileEntry* folder, const std::string& above, int depth) const {
    for (const auto& f : list(folder)) {
      const auto path = above + f.name;
      if (f.folder) { // MyDOS's: eight sectors in a row
        bool fresh = true;
        for (std::uint64_t n = 0; n < 8; ++n) {
          fresh = use.claim(f.where + n, path) && fresh;
        }
        if (fresh && depth < 16) {
          check_folder(faults, use, &f, path + "/", depth + 1);
        }
        continue;
      }
      std::set<std::uint64_t> seen;
      std::uint64_t last = 0;
      const char* problem = nullptr;
      for (auto at = f.where; at != 0;) {
        if (at > count_) {
          problem = "its chain of sectors leads off the disk";
          break;
        }
        if (!seen.insert(at).second) {
          problem = "its chain of sectors loops";
          break;
        }
        const auto s = sector(at);
        const auto end = std::span(s).last(3);
        if (f.more != kNoNumber && end[0] >> 2 != static_cast<int>(f.more)) {
          problem = "its chain of sectors runs into another file's";
          break;
        }
        (void)use.claim(at, path);
        last = at;
        at = static_cast<std::uint64_t>(f.more == kNoNumber ? end[0] : end[0] & 3) << 8 | end[1];
      }
      if (problem != nullptr && faults.add(path, problem, last != 0 ? "it ends there" : "")) {
        const auto from = last * sector_ - 3;
        const auto kept = f.more == kNoNumber ? 0 : source_->bytes(from, 1)[0] & 0xFC;
        faults.disk().write(*source_, from, std::array<std::uint8_t, 2>{static_cast<std::uint8_t>(kept), 0});
      }
    }
  }

  using Name = std::array<std::uint8_t, 11>;

  [[nodiscard]] static std::string shown(const Name& name) {
    const auto stem = part(std::span(name).first(8)), extension = part(std::span(name).last(3));
    return extension.empty() ? stem : stem + "." + extension;
  }
  // Capitals and digits, a letter first.
  [[nodiscard]] Name new_name(std::string_view wanted) const {
    const auto [stem, extension] = split_name(wanted);
    const auto letters = [](std::string_view s) {
      auto out = upper(plain_letters(s, ""));
      std::erase_if(out, [](char c) { return !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')); });
      return out;
    };
    auto base = letters(stem);
    const auto end = letters(extension);
    if (base.empty() || base[0] < 'A') {
      base.insert(0, "F");
    }
    Name name{};
    name.fill(' ');
    std::copy_n(base.begin(), std::min<std::size_t>(base.size(), 8), name.begin());
    std::copy_n(end.begin(), std::min<std::size_t>(end.size(), 3), name.begin() + 8);
    for (const auto& f : list(nullptr)) {
      if (f.name == shown(name)) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }
  [[nodiscard]] std::uint64_t entry_at(int n) const {
    return (kDirectory - 1 + static_cast<std::uint64_t>(n / 8)) * sector_ + static_cast<std::uint64_t>(n % 8) * 16;
  }
  [[nodiscard]] int find(const FileEntry& file) const {
    for (int n = 0; n < 64; ++n) {
      const auto e = entry(kDirectory, n);
      if (e[0] == 0) {
        break;
      }
      if ((e[0] & 0x80) == 0 && (e[0] & 0x50) != 0 && le16(e, 3) == file.where) {
        return n;
      }
    }
    throw std::runtime_error("\"" + file.name + "\" isn't on it");
  }
  void save_map(EditSource& disk, std::vector<std::uint8_t>& map, int freed) const {
    const auto free = static_cast<unsigned>(static_cast<int>(le16(map, 3)) + freed);
    map[3] = static_cast<std::uint8_t>(free);
    map[4] = static_cast<std::uint8_t>(free >> 8);
    disk.write(*source_, 359ull * sector_, map);
  }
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

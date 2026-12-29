// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <functional>
#include <limits>
#include <set>
#include <stdexcept>

// SpartaDOS on the Atari 8-bit, and BW-DOS and SpartaDOS X after it. Sectors count from 1; sector 1 is about the disk.
// A file is a chain of sector maps, each with the next one, the one before and the file's sectors in their order (0: a
// gap, all zeros). A folder is a file of 23-byte entries: what it is, its first map, its length, name, date and time;
// the first is the folder's own, with the length of the folder and the map of the one it is in. A map of the disk has a
// bit for each sector, 1 for a free one.

namespace vitrine::media {
namespace {

constexpr std::size_t kEntry = 23;
constexpr std::uint8_t kInUse = 0x08, kErased = 0x10, kFolder = 0x20;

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

  [[nodiscard]] bool can_change() const override { return true; }
  [[nodiscard]] bool has_folders() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* in, const NewFile& file) const override {
    if (file.bytes.size() > 0xFFFFFF) {
      throw std::runtime_error("it is too large for a SpartaDOS file");
    }
    const auto name = new_name(in, file.name, {});
    Change change(*this);
    const auto map = change.store(disk, {}, file.bytes);
    enter(disk, change, in, name, kInUse, map, file.bytes.size(), file.date);
    change.save(disk);
    return shown(name);
  }

  std::string make_folder(EditSource& disk, const FileEntry* in, std::string_view wanted) const override {
    const auto name = new_name(in, wanted, {});
    std::vector<std::uint8_t> own(kEntry);
    put_le16(own, 1, map_of(in));
    put_le16(own, 3, kEntry);
    std::ranges::copy(name, own.begin() + 6);
    Change change(*this);
    const auto map = change.store(disk, {}, own);
    enter(disk, change, in, name, kInUse | kFolder, map, 0, {}); // the folder itself knows its length
    change.save(disk);
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* in, const FileEntry& file) const override {
    if (file.folder && !list(&file).empty()) {
      throw std::runtime_error("the folder isn't empty");
    }
    Change change(*this);
    const auto chain = follow(file.where);
    for (const auto& sectors : {chain.maps, chain.sectors}) {
      for (const auto n : sectors) {
        change.release(n);
      }
    }
    auto d = folder(map_of(in));
    d[find(d, file)] = kErased;
    (void)change.store(disk, follow(map_of(in)), d);
    change.save(disk);
  }

  std::string rename(EditSource& disk, const FileEntry* in, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(in, wanted, file.name);
    Change change(*this);
    auto d = folder(map_of(in));
    std::ranges::copy(name, d.begin() + static_cast<std::ptrdiff_t>(find(d, file) + 6));
    (void)change.store(disk, follow(map_of(in)), d);
    if (file.folder) {
      auto own = folder(file.where);
      std::ranges::copy(name, own.begin() + 6);
      (void)change.store(disk, follow(file.where), own);
    }
    change.save(disk);
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const std::uint64_t total = le16(boot_, 11);
    BlockUse use(total + 1, "sector");
    use.reserve(1, 3); // the disk's three boot sectors

    const std::uint64_t map_sector = le16(boot_, 16);
    use.reserve(map_sector, boot_[15]);

    // The final sector is an XINIT quirk: the sector map and the count leave it out.
    if (total == 720) {
      use.reserve(total);
    }

    struct CheckChain {
      std::vector<std::uint64_t> maps, sectors;
      std::string problem;
    };
    // A file's map can have old numbers after its last sector: `count` is how many are its own.
    static constexpr auto kAll = std::numeric_limits<std::uint64_t>::max();
    const auto follow_check = [&](std::uint64_t map, std::uint64_t count = std::numeric_limits<std::uint64_t>::max()) {
      CheckChain out;
      std::set<std::uint64_t> seen;
      while (map != 0) {
        if (map > total) {
          out.problem = "it leaves the disk";
          break;
        }
        if (!seen.insert(map).second) {
          out.problem = "it loops";
          break;
        }
        out.maps.push_back(map);
        const auto m = source_->bytes((map - 1) * sector_, sector_);
        for (std::size_t at = 4; at + 2 <= sector_ && count != 0; at += 2, --count) {
          const std::uint64_t n = le16(m, at);
          if (n != 0) {
            if (n > total) {
              out.problem = "it leaves the disk";
              return out;
            }
            out.sectors.push_back(n);
          }
        }
        map = le16(m, 0);
      }
      return out;
    };

    const std::uint64_t top_map = le16(boot_, 9);
    const auto top = follow_check(top_map);
    if (!top.problem.empty()) {
      faults.add({},
                 top.problem == "it loops" ? "the disk's top-folder chain of sectors loops"
                                           : "the disk's top-folder chain of sectors leaves the disk",
                 "");
    } else {
      for (const auto n : top.maps) {
        use.reserve(n);
      }
      for (const auto n : top.sectors) {
        if (n != 0) {
          use.reserve(n);
        }
      }
    }

    std::function<void(std::uint64_t)> walk_folder;
    walk_folder = [&](std::uint64_t folder_map) {
      const auto chain = follow_check(folder_map);
      if (!chain.problem.empty()) {
        return;
      }
      const auto d = folder(folder_map);
      for (std::size_t at = kEntry; at + kEntry <= d.size(); at += kEntry) {
        const auto e = std::span(d).subspan(at, kEntry);
        if (e[0] == 0) {
          break;
        }
        if ((e[0] & kInUse) == 0 || (e[0] & kErased) != 0) {
          continue;
        }
        auto name = text(e.subspan(6, 8));
        if (const auto extension = text(e.subspan(14, 3)); !extension.empty()) {
          name += "." + extension;
        }
        const std::uint64_t map = le16(e, 1);
        const std::uint64_t length = le16(e, 3) | std::uint64_t{e[5]} << 16;
        const auto file = follow_check(map, (e[0] & kFolder) != 0 ? kAll : (length + sector_ - 1) / sector_);
        if (!file.problem.empty()) {
          faults.add(name,
                     file.problem == "it loops" ? "its chain of sectors loops" : "its chain of sectors leaves the disk",
                     "");
          continue;
        }
        for (const auto n : file.maps) {
          (void)use.claim(n, name);
        }
        for (const auto n : file.sectors) {
          (void)use.claim(n, name);
        }
        if ((e[0] & kFolder) != 0) {
          walk_folder(map);
        }
      }
    };
    walk_folder(top_map);

    use.note_shared(faults, false);
    if (!faults.found().empty()) { // what is free can't be told
      return;
    }

    const auto map = source_->bytes((map_sector - 1) * sector_, boot_[15] * sector_);
    const bool write = use.compare_map(faults, 1, total + 1, [&](std::uint64_t n) {
      if (n / 8 >= map.size()) {
        return false;
      }
      return (map[n / 8] & Change::bit(n)) != 0;
    });

    std::uint64_t free = 0;
    for (std::uint64_t n = 1; n <= total; ++n) {
      if (!use.taken(n)) {
        ++free;
      }
    }
    if (le16(boot_, 13) != free) {
      if (faults.add_minor({},
                           std::format("it says {} are free, but {} are", use.count(le16(boot_, 13)), use.count(free)),
                           "the free sectors are counted again")) {
        auto boot = boot_;
        put_le16(boot, 13, free);
        ++boot[38];
        faults.disk().write(*source_, 0, boot);
      }
    }

    if (write) {
      auto new_map = map;
      std::ranges::fill(new_map, std::uint8_t{0});
      for (std::uint64_t n = 1; n <= total && n / 8 < new_map.size(); ++n) {
        if (!use.taken(n)) {
          new_map[n / 8] |= Change::bit(n);
        }
      }
      faults.disk().write(*source_, (map_sector - 1) * sector_, new_map);
    }
  }

private:
  // A file's sector maps and its own sectors, of which 0 is a gap.
  struct Chain {
    std::vector<std::uint64_t> maps, sectors;
  };

  // The disk's own sector and its map while something is changed.
  class Change {
  public:
    explicit Change(const SpartaDos& on)
        : on_(on), boot_(on.boot_),
          map_(on.source_->bytes((le16(boot_, 16) - std::uint64_t{1}) * on.sector_, boot_[15] * on.sector_)) {}

    [[nodiscard]] std::uint64_t take() {
      const std::uint64_t total = le16(boot_, 11);
      for (std::uint64_t n = 1; n <= total && n / 8 < map_.size(); ++n) {
        if (auto& bits = map_[n / 8]; (bits & bit(n)) != 0) {
          bits &= static_cast<std::uint8_t>(~bit(n));
          put_le16(boot_, 13, le16(boot_, 13) - std::uint64_t{1});
          return n;
        }
      }
      throw std::runtime_error("there isn't enough room on the disk");
    }
    void release(std::uint64_t n) {
      if (n != 0 && n / 8 < map_.size() && (map_[n / 8] & bit(n)) == 0) {
        map_[n / 8] |= bit(n);
        put_le16(boot_, 13, le16(boot_, 13) + std::uint64_t{1});
      }
    }
    // Writes a file, in the sectors that it has and as many more as it needs. Gives its first map.
    std::uint64_t store(EditSource& disk, Chain chain, std::span<const std::uint8_t> bytes) {
      const auto size = on_.sector_, each = (size - 4) / 2;
      const auto need = (bytes.size() + size - 1) / size;
      chain.sectors.resize(std::max(chain.sectors.size(), need));
      while (chain.maps.empty() || chain.maps.size() * each < need) {
        chain.maps.push_back(take());
      }
      for (std::size_t n = 0; n < need; ++n) {
        auto& sector = chain.sectors[n];
        sector = sector == 0 ? take() : sector;
        std::vector<std::uint8_t> data(size);
        const auto part = bytes.subspan(n * size);
        std::ranges::copy(part.first(std::min(part.size(), size)), data.begin());
        disk.write(*on_.source_, (sector - 1) * size, data);
      }
      for (std::size_t m = 0; m < chain.maps.size(); ++m) {
        std::vector<std::uint8_t> map(size);
        put_le16(map, 0, m + 1 < chain.maps.size() ? chain.maps[m + 1] : 0);
        put_le16(map, 2, m != 0 ? chain.maps[m - 1] : 0);
        for (std::size_t n = m * each; n < std::min((m + 1) * each, chain.sectors.size()); ++n) {
          put_le16(map, 4 + (n - m * each) * 2, chain.sectors[n]);
        }
        disk.write(*on_.source_, (chain.maps[m] - 1) * size, map);
      }
      return chain.maps.front();
    }
    void save(EditSource& disk) {
      ++boot_[38]; // how often the disk was written to, by which DOS knows that it is another one
      disk.write(*on_.source_, 0, boot_);
      disk.write(*on_.source_, (le16(boot_, 16) - std::uint64_t{1}) * on_.sector_, map_);
    }

    [[nodiscard]] static std::uint8_t bit(std::uint64_t n) { return static_cast<std::uint8_t>(0x80 >> (n % 8)); }

  private:
    const SpartaDos& on_;
    std::vector<std::uint8_t> boot_, map_;
  };

  [[nodiscard]] std::uint64_t map_of(const FileEntry* in) const { return in != nullptr ? in->where : le16(boot_, 9); }
  [[nodiscard]] Chain follow(std::uint64_t map) const {
    Chain out;
    const std::uint64_t total = le16(boot_, 11);
    std::set<std::uint64_t> seen;
    while (map != 0) {
      if (map > total || !seen.insert(map).second) {
        throw std::runtime_error("a list of sectors is damaged, so changing this isn't safe");
      }
      const auto m = source_->bytes((map - 1) * sector_, sector_);
      out.maps.push_back(map);
      for (std::size_t at = 4; at + 2 <= sector_; at += 2) {
        out.sectors.push_back(le16(m, at));
        if (out.sectors.back() > total) {
          throw std::runtime_error("a list of sectors is damaged, so changing this isn't safe");
        }
      }
      map = le16(m, 0);
    }
    while (!out.sectors.empty() && out.sectors.back() == 0) {
      out.sectors.pop_back();
    }
    return out;
  }
  // Puts an entry in a folder, in a deleted one's place or at the end.
  void enter(EditSource& disk, Change& change, const FileEntry* in, std::string_view name, unsigned what,
             std::uint64_t map, std::uint64_t size, const std::string& date) const {
    auto d = folder(map_of(in));
    std::size_t at = kEntry;
    while (at + kEntry <= d.size() && (d[at] & kInUse) != 0 && (d[at] & kErased) == 0) {
      at += kEntry;
    }
    if (at + kEntry > d.size()) {
      constexpr std::size_t kMostEntries = 1424; // the most that DOS makes room for, in 32 KB
      if (at / kEntry >= kMostEntries) {
        throw std::runtime_error("the folder is full");
      }
      d.resize(at + kEntry);
      put_length(d, d.size());
    }
    const auto e = std::span(d).subspan(at, kEntry);
    std::ranges::fill(e, std::uint8_t{0});
    e[0] = static_cast<std::uint8_t>(what);
    put_le16(e, 1, map);
    put_length(e, size);
    std::ranges::copy(name, e.begin() + 6);
    std::array<unsigned, 6> t{1980, 1, 1, 0, 0, 0};
    (void)std::sscanf(date.c_str(), "%4u-%2u-%2u %2u:%2u:%2u", &t[0], &t[1], &t[2], &t[3], &t[4], &t[5]);
    e[17] = static_cast<std::uint8_t>(t[2]);
    e[18] = static_cast<std::uint8_t>(t[1]);
    e[19] = static_cast<std::uint8_t>(t[0] % 100);
    e[20] = static_cast<std::uint8_t>(t[3]);
    e[21] = static_cast<std::uint8_t>(t[4]);
    e[22] = static_cast<std::uint8_t>(t[5]);
    (void)change.store(disk, follow(map_of(in)), d);
  }
  static void put_length(std::span<std::uint8_t> e, std::uint64_t size) {
    put_le16(e, 3, size);
    e[5] = static_cast<std::uint8_t>(size >> 16);
  }
  [[nodiscard]] static std::size_t find(std::span<const std::uint8_t> folder, const FileEntry& file) {
    for (std::size_t at = kEntry; at + kEntry <= folder.size(); at += kEntry) {
      if ((folder[at] & kInUse) != 0 && (folder[at] & kErased) == 0 && le16(folder, at + 1) == file.where) {
        return at;
      }
    }
    throw std::runtime_error("that file isn't on the disk");
  }
  // Eight letters and an ending of three, as eleven.
  [[nodiscard]] std::string new_name(const FileEntry* in, std::string_view wanted, std::string_view but) const {
    auto [stem, ending] = split_name(upper(plain_letters(wanted, "")));
    for (auto* part : {&stem, &ending}) {
      for (auto& c : *part) {
        c = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : '_';
      }
    }
    if (stem.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    stem.resize(8, ' ');
    ending.resize(3, ' ');
    const auto name = stem + ending;
    const auto shown = SpartaDos::shown(name);
    for (const auto& f : list(in)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }
  [[nodiscard]] static std::string shown(std::string_view name) {
    const auto trimmed = [](std::string_view s) { return std::string(s.substr(0, s.find_last_not_of(' ') + 1)); };
    const auto ending = trimmed(name.substr(8));
    return trimmed(name.substr(0, 8)) + (ending.empty() ? "" : "." + ending);
  }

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

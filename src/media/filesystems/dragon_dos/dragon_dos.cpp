// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <optional>
#include <set>
#include <stdexcept>

// DragonDOS, the Dragon's own, and SuperDOS after it. Sectors of 256 bytes, 18 a track, counted from the disk's start;
// a disk of two sides has 36 to its track, one side's after the other's. Track 20 is the directory and track 16 a copy
// of it. Its first two sectors are a map with a bit for each sector, set for a free one, the lowest bit first; the
// first ends with the tracks and the sectors of a track, and those two inverted, which is the mark this goes by. The
// other 16 hold ten entries of 25 bytes each:
//    0      flags: 80h deleted, 20h goes on in another entry, 08h the directory's end, 02h protected, 01h an entry that
//           another goes on in
//    1-11   the name and its extension, padded with zeros
//    12-23  four runs of sectors: the first sector's number, high byte first, and how many (in an entry another goes on
//           in, seven of them from byte 1)
//    24     the bytes used in the last sector (0: all of them), or the number of the entry it goes on in
// BASIC's own files begin with nine bytes: 55h, the kind (1 BASIC, 2 machine code), where it loads, its length, where
// it starts and AAh. They are part of the file here, as they are to the Dragon.
// Worked out from the disks themselves and what is published about the format.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256, kEntrySize = 25, kEntriesPerSector = 10, kEntries = 160;
constexpr std::size_t kSideSectors = 18, kDirectoryTrack = 20, kCopyTrack = 16;
constexpr std::size_t kMapBytes = 0xB4; // of each of the map's two sectors
constexpr std::size_t kLongestRun = 255;
constexpr std::uint8_t kDeleted = 0x80, kGoesOn = 0x20, kEnd = 0x08, kProtected = 0x02, kContinuation = 0x01;
constexpr std::uint8_t kUnused = kDeleted | kEnd | kContinuation; // as DSKINIT leaves an entry

struct Run {
  std::size_t first = 0;
  std::size_t count = 0;
};
using Entry = std::array<std::uint8_t, kEntrySize>;

// A disk's sectors a track, or nothing if it has no DragonDOS directory.
std::optional<std::size_t> sectors_of_track(const Source& source, std::size_t directory_track) {
  for (const std::size_t sectors : {kSideSectors, 2 * kSideSectors}) {
    const auto shape = source.bytes(directory_track * sectors * kSector + 0xFC, 4);
    if (shape[1] == sectors && (shape[0] ^ shape[2]) == 0xFF && (shape[1] ^ shape[3]) == 0xFF &&
        shape[0] > directory_track) {
      return sectors;
    }
  }
  return std::nullopt;
}

class DragonDos : public FilingSystem {
public:
  DragonDos(std::shared_ptr<const Source> source, std::size_t sectors)
      : source_(std::move(source)), sectors_(sectors), directory_(kDirectoryTrack * sectors * kSector) {
    total_ = std::size_t{source_->bytes(directory_ + 0xFC, 1)[0]} * sectors_;
    for (std::size_t i = 0; i < kEntries; ++i) {
      const auto bytes = source_->bytes(place(i), kEntrySize);
      std::ranges::copy(bytes, entries_[i].begin());
    }
  }

  // Whether the entries make sense: their runs lie on the disk.
  [[nodiscard]] bool plausible() const {
    std::size_t files = 0;
    std::size_t good = 0;
    for (std::size_t i = 0; i < used_entries(); ++i) {
      if (is_file(i)) {
        ++files;
        good += runs(i) ? 1 : 0;
      }
    }
    return good * 2 >= files;
  }

  [[nodiscard]] std::string name() const override { return "Dragon DOS"; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = 0;
    for (std::size_t sector = 0; sector < total_; ++sector) {
      free += is_free(sector) ? kSector : 0;
    }
    return free;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 0; i < used_entries(); ++i) {
      if (!is_file(i)) {
        continue;
      }
      FileEntry f;
      f.name = file_name(entries_[i]);
      f.where = i;
      f.attributes = (entries_[i][0] & kProtected) != 0 ? "read-only" : "";
      if (const auto pieces = runs(i)) {
        f.size = size_of(*pieces, i);
        const auto start =
            pieces->empty() ? std::vector<std::uint8_t>(9) : source_->bytes(pieces->front().first * kSector, 9);
        if (start[0] == 0x55 && start[8] == 0xAA) {
          f.kind = start[1] == 1 ? "BASIC"
                   : start[1] == 2
                       ? std::format("machine code, {:04X} to run at {:04X}", start[2] << 8 | start[3],
                                     start[6] << 8 | start[7])
                       : "";
        }
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    const auto pieces = runs(static_cast<std::size_t>(file.where));
    if (!pieces) {
      data.problem = "its list of sectors doesn't end, or leads off the disk";
      return data;
    }
    for (const auto& run : *pieces) {
      auto part = read_run(*source_, run.first * kSector, run.count * kSector);
      for (const auto& bad : part.bad) {
        data.bad.push_back({data.bytes.size() + bad.offset, bad.length});
      }
      if (data.problem.empty()) {
        data.problem = part.problem;
      }
      part.bytes.resize(run.count * kSector);
      data.bytes.insert(data.bytes.end(), part.bytes.begin(), part.bytes.end());
    }
    data.bytes.resize(static_cast<std::size_t>(size_of(*pieces, static_cast<std::size_t>(file.where))));
    std::erase_if(data.bad, [&](const Range& r) { return r.offset >= data.bytes.size(); });
    return data;
  }

  // ---- changing it ----

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, nullptr);
    auto entries = entries_;
    auto map = this->map();
    const auto pieces = allocate(map, (file.bytes.size() + kSector - 1) / kSector);
    // the file's entries: four runs in the first, seven in each it goes on in
    std::vector<std::size_t> chain{free_entry(entries, 0)};
    for (std::size_t left = pieces.size(); left > 4 + 7 * (chain.size() - 1);) {
      chain.push_back(free_entry(entries, chain.back() + 1));
    }
    std::size_t next_run = 0;
    for (std::size_t n = 0; n < chain.size(); ++n) {
      auto& e = entries[chain[n]];
      const bool ended = is_end(e);
      e.fill(0);
      if (n == 0) {
        set_name(e, name);
      } else {
        e[0] = kContinuation;
      }
      for (std::size_t at = n == 0 ? 12 : 1, k = 0; k < (n == 0 ? 4u : 7u) && next_run < pieces.size(); ++k, at += 3) {
        const auto& run = pieces[next_run++];
        e[at] = static_cast<std::uint8_t>(run.first >> 8);
        e[at + 1] = static_cast<std::uint8_t>(run.first);
        e[at + 2] = static_cast<std::uint8_t>(run.count);
      }
      if (n + 1 < chain.size()) {
        e[0] |= kGoesOn;
        e[24] = static_cast<std::uint8_t>(chain[n + 1]);
      } else {
        e[24] = static_cast<std::uint8_t>(file.bytes.size() % kSector);
      }
      if (ended && chain[n] + 1 < kEntries) { // the directory's end moves on by one
        entries[chain[n] + 1].fill(0);
        entries[chain[n] + 1][0] = kUnused;
      }
    }
    std::size_t done = 0;
    for (const auto& run : pieces) {
      std::vector<std::uint8_t> sectors(run.count * kSector);
      const auto count = std::min(sectors.size(), file.bytes.size() - done);
      std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(done), count, sectors.begin());
      disk.write(*source_, run.first * kSector, sectors);
      done += count;
    }
    save(disk, entries, map);
    return file_name(entries[chain.front()]);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto entry = static_cast<std::size_t>(file.where);
    const auto pieces = runs(entry);
    if (!pieces) {
      throw std::runtime_error("the file's list of sectors is damaged, so deleting it isn't safe");
    }
    auto entries = entries_;
    auto map = this->map();
    for (const auto& run : *pieces) {
      for (std::size_t sector = run.first; sector < run.first + run.count; ++sector) {
        if (!in_directory(sector)) {
          set_free(map, sector, true);
        }
      }
    }
    for (std::size_t at = entry;;) {
      const bool more = (entries[at][0] & kGoesOn) != 0;
      entries[at][0] |= kDeleted | kContinuation;
      if (!more) {
        break;
      }
      at = entries[at][24];
    }
    save(disk, entries, map);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view name) const override {
    auto entries = entries_;
    auto& e = entries[static_cast<std::size_t>(file.where)];
    set_name(e, new_name(name, &file));
    save(disk, entries, map());
    return file_name(e);
  }

  // ---- looking it over ----

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    const auto mapped = std::min(total_, 2 * kMapBytes * 8);
    BlockUse use(total_, "sector");
    use.reserve(kDirectoryTrack * sectors_, kSideSectors);
    if (has_copy()) {
      use.reserve(kCopyTrack * sectors_, kSideSectors);
    }
    for (std::size_t i = 0; i < used_entries(); ++i) {
      if (!is_file(i)) {
        continue;
      }
      const auto path = file_name(entries_[i]);
      const auto pieces = runs(i);
      if (!pieces) {
        faults.add(path, "its list of sectors doesn't end, or leads off the disk");
        continue;
      }
      for (const auto& run : *pieces) {
        for (std::size_t sector = run.first; sector < run.first + run.count; ++sector) {
          (void)use.claim(sector, path);
        }
      }
    }
    use.note_shared(faults, true);
    if (!faults.mended() &&
        use.compare_map(faults, 0, mapped, [&](std::uint64_t n) { return is_free(static_cast<std::size_t>(n)); })) {
      auto map = this->map();
      for (std::size_t sector = 0; sector < mapped; ++sector) {
        set_free(map, sector, !use.taken(sector));
      }
      save(faults.disk(), entries_, map);
    }
  }

private:
  using Entries = std::array<Entry, kEntries>;
  using Name = std::pair<std::string, std::string>;

  [[nodiscard]] std::size_t place(std::size_t entry) const {
    return directory_ + (2 + entry / kEntriesPerSector) * kSector + entry % kEntriesPerSector * kEntrySize;
  }
  // Whether a sector is the directory's or its copy's: one side's worth, so half of a track of two sides.
  [[nodiscard]] bool in_directory(std::size_t sector) const {
    const auto track = sector / sectors_;
    return (track == kDirectoryTrack || track == kCopyTrack) && sector % sectors_ < kSideSectors;
  }
  [[nodiscard]] bool has_copy() const { return sectors_of_track(*source_, kCopyTrack) == sectors_; }
  // The directory's end. A file with only its end bit set (Disk Doctor has one, to hide it) isn't: what it holds is
  // still taken.
  [[nodiscard]] static bool is_end(const Entry& e) { return (e[0] & (kDeleted | kEnd)) == (kDeleted | kEnd); }
  // The entries before it.
  [[nodiscard]] std::size_t used_entries() const {
    const auto end = std::ranges::find_if(entries_, is_end);
    return static_cast<std::size_t>(end - entries_.begin());
  }
  [[nodiscard]] bool is_file(std::size_t entry) const {
    return (entries_[entry][0] & (kDeleted | kContinuation)) == 0 && entries_[entry][1] != 0;
  }

  // A file's runs of sectors; nothing if they don't end or lead off the disk.
  [[nodiscard]] std::optional<std::vector<Run>> runs(std::size_t entry) const {
    std::vector<Run> out;
    std::set<std::size_t> seen;
    for (bool first = true;; first = false) {
      if (entry >= kEntries || !seen.insert(entry).second) {
        return std::nullopt;
      }
      const auto& e = entries_[entry];
      for (std::size_t at = first ? 12 : 1, k = 0; k < (first ? 4u : 7u); ++k, at += 3) {
        const Run run{static_cast<std::size_t>(e[at] << 8 | e[at + 1]), e[at + 2]};
        if (run.count == 0) {
          continue;
        }
        if (run.first + run.count > total_) {
          return std::nullopt;
        }
        out.push_back(run);
      }
      if ((e[0] & kGoesOn) == 0) {
        return out;
      }
      entry = e[24];
    }
  }
  [[nodiscard]] std::uint64_t size_of(const std::vector<Run>& pieces, std::size_t entry) const {
    std::uint64_t sectors = 0;
    for (const auto& run : pieces) {
      sectors += run.count;
    }
    while ((entries_[entry][0] & kGoesOn) != 0) { // (runs() has seen that it ends)
      entry = entries_[entry][24];
    }
    const std::uint64_t last = entries_[entry][24];
    return sectors == 0 || last == 0 ? sectors * kSector : (sectors - 1) * kSector + last;
  }

  [[nodiscard]] static std::string letters(std::span<const std::uint8_t> bytes) {
    std::string out;
    for (const auto c : bytes) {
      if (c == 0) {
        break;
      }
      out += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
    }
    return out;
  }
  [[nodiscard]] static std::string file_name(const Entry& e) {
    const auto extension = letters(std::span(e).subspan(9, 3));
    return letters(std::span(e).subspan(1, 8)) + (extension.empty() ? "" : "." + extension);
  }

  // The name a file is to have: eight letters and three, in capitals, and no other file's.
  [[nodiscard]] Name new_name(std::string_view wanted, const FileEntry* but) const {
    auto [stem, extension] = split_name(upper(plain_letters(wanted, "/:*?\",;\\")));
    std::ranges::replace(stem, '.', '-');
    stem.resize(std::min<std::size_t>(stem.size(), 8));
    extension.resize(std::min<std::size_t>(extension.size(), 3));
    if (stem.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    const auto whole = stem + (extension.empty() ? "" : "." + extension);
    for (const auto& f : list()) {
      if (f.name == whole && (but == nullptr || f.where != but->where)) {
        throw std::runtime_error("there is a file named \"" + whole + "\" on it already");
      }
    }
    return {std::move(stem), std::move(extension)};
  }
  static void set_name(Entry& e, const Name& name) {
    std::fill_n(e.begin() + 1, 11, std::uint8_t{0});
    std::ranges::copy(name.first, e.begin() + 1);
    std::ranges::copy(name.second, e.begin() + 9);
  }
  [[nodiscard]] static std::size_t free_entry(const Entries& entries, std::size_t from) {
    bool ended = false; // everything after the end is free, whatever is in it
    for (std::size_t i = 0; i < kEntries; ++i) {
      ended = ended || is_end(entries[i]);
      if (i >= from && (ended || (entries[i][0] & kDeleted) != 0)) {
        return i;
      }
    }
    throw std::runtime_error("its directory is full");
  }

  // The map's two sectors, one after the other.
  [[nodiscard]] std::vector<std::uint8_t> map() const { return source_->bytes(directory_, 2 * kSector); }
  static std::uint8_t& map_byte(std::vector<std::uint8_t>& map, std::size_t sector) {
    const auto at = sector / 8;
    return map[at < kMapBytes ? at : kSector + at - kMapBytes];
  }
  static bool is_free(std::vector<std::uint8_t>& map, std::size_t sector) {
    return (map_byte(map, sector) >> (sector % 8) & 1) != 0;
  }
  static void set_free(std::vector<std::uint8_t>& map, std::size_t sector, bool free) {
    const auto bit = static_cast<std::uint8_t>(1u << (sector % 8));
    auto& byte = map_byte(map, sector);
    byte = static_cast<std::uint8_t>(free ? byte | bit : byte & ~bit);
  }
  [[nodiscard]] bool is_free(std::size_t sector) const {
    if (map_.empty()) {
      map_ = map();
    }
    return sector / 8 < 2 * kMapBytes && is_free(map_, sector);
  }

  // Room for `wanted` sectors, taken from the map: the run nearest the directory that holds them all, or else the
  // largest there are.
  [[nodiscard]] std::vector<Run> allocate(std::vector<std::uint8_t>& map, std::size_t wanted) const {
    const auto last = std::min({total_, 2 * kMapBytes * 8, static_cast<std::size_t>(source_->size() / kSector)});
    std::vector<Run> out;
    while (wanted != 0) {
      std::vector<Run> holes;
      for (std::size_t sector = 0; sector < last; ++sector) {
        if (!is_free(map, sector)) {
          continue;
        }
        if (!holes.empty() && holes.back().first + holes.back().count == sector && holes.back().count < kLongestRun) {
          ++holes.back().count;
        } else {
          holes.push_back({sector, 1});
        }
      }
      if (holes.empty()) {
        throw std::runtime_error("there isn't room for it on the disk");
      }
      const auto middle = static_cast<std::ptrdiff_t>(kDirectoryTrack * sectors_);
      const auto better = [&](const Run& a, const Run& b) {
        const bool a_whole = a.count >= wanted;
        const bool b_whole = b.count >= wanted;
        if (a_whole != b_whole) {
          return a_whole;
        }
        if (!a_whole) {
          return a.count > b.count;
        }
        return std::abs(static_cast<std::ptrdiff_t>(a.first) - middle) <
               std::abs(static_cast<std::ptrdiff_t>(b.first) - middle);
      };
      auto best = *std::ranges::min_element(holes, better);
      best.count = std::min(best.count, wanted);
      for (std::size_t i = 0; i < best.count; ++i) {
        set_free(map, best.first + i, false);
      }
      wanted -= best.count;
      out.push_back(best);
    }
    return out;
  }

  // The directory back on the disk, and its copy if the disk has one.
  void save(EditSource& disk, const Entries& entries, const std::vector<std::uint8_t>& map) const {
    const bool copied = has_copy();
    for (const std::size_t track : {kDirectoryTrack, kCopyTrack}) {
      if (track == kCopyTrack && !copied) {
        continue;
      }
      const auto start = track * sectors_ * kSector;
      disk.write(*source_, start, map);
      for (std::size_t i = 0; i < kEntries; ++i) {
        disk.write(*source_, start + place(i) - directory_, entries[i]);
      }
    }
  }

  std::shared_ptr<const Source> source_;
  std::size_t sectors_;
  std::size_t directory_;
  std::size_t total_ = 0; // sectors
  Entries entries_{};
  mutable std::vector<std::uint8_t> map_;
};

} // namespace

std::unique_ptr<FilingSystem> open_dragon_dos(std::shared_ptr<const Source> source) {
  const auto sectors = sectors_of_track(*source, kDirectoryTrack);
  if (!sectors) {
    return nullptr;
  }
  auto files = std::make_unique<DragonDos>(std::move(source), *sectors);
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

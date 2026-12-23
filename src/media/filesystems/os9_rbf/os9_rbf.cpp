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

// Microware's OS-9 for the 6809 (and NitrOS-9 after it) on the Dragon, the Color Computer and others: its Random Block
// File manager's disks. Sectors of 256 bytes, counted from the disk's start; every number has its high byte first.
// Sector 0 describes the disk: its sectors (3 bytes), the bytes of the map (at 4), the sectors to a bit of it (6), the
// top directory's descriptor (8), and its name (1Fh), whose last letter has its top bit set. From sector 1 on is the
// map, with a bit set for what is taken, the highest bit first. A file or a directory has a sector for its descriptor:
//    0      what it is and who may use it: 80h a directory, 40h not to be shared, then execute, write and read for
//           everyone and for its owner
//    3-7    when it last changed: the year (from 1900), month, day, hour, minute
//    8      how many directories have it
//    9-12   its length
//    13-15  when it was made
//    16-    48 runs of sectors: the first (3 bytes) and how many (2)
// A directory is a file of entries of 32 bytes: a name of 28 letters, ending as the disk's does, and at 29 the sector
// of the descriptor. A deleted one starts with 0. The first two are ".." and ".".
// Microware's OS-9 System Programmer's Manual describes all of it.
//
// A disk may have a first track in single density with fewer sectors than the others (the Dragon Beta's: 10, then 16 a
// track). OS-9 counts no sectors that aren't there, but a plain image keeps their places: ShortTrackSource leaves
// them out.

namespace vitrine::media {
namespace {

constexpr std::uint64_t kSector = 256;
constexpr std::size_t kEntrySize = 32, kNameLetters = 28, kEntryDescriptor = 29;
constexpr std::size_t kRunsAt = 16, kRunSize = 5, kRuns = 48;
constexpr std::uint8_t kDirectory = 0x80;
constexpr std::uint8_t kDataAttributes = 0x0B;    // the owner reads and writes, others read
constexpr std::uint8_t kProgramAttributes = 0x2F; // and everyone may run it
constexpr std::uint8_t kFolderAttributes = 0xBF;
constexpr std::uint64_t kGrowth = 8;                  // sectors a full directory gets at a time, as OS-9 gives them
constexpr std::uint64_t kLargestDirectory = 1u << 20; // bytes: more than any real one

struct Run {
  std::uint64_t first = 0;
  std::uint64_t count = 0;
};
using Sector = std::array<std::uint8_t, kSector>;

std::uint32_t be16(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at]) << 8 | d[at + 1];
}
std::uint32_t be24(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at]) << 16 | be16(d, at + 1);
}
void put(std::span<std::uint8_t> d, std::size_t at, std::size_t bytes, std::uint64_t value) {
  for (std::size_t i = 0; i < bytes; ++i) {
    d[at + i] = static_cast<std::uint8_t>(value >> (8 * (bytes - 1 - i)));
  }
}

// A name whose last letter has its top bit set.
std::string letters(std::span<const std::uint8_t> bytes) {
  std::string out;
  for (const auto byte : bytes) {
    const auto c = static_cast<std::uint8_t>(byte & 0x7F);
    if (byte == 0) {
      break;
    }
    out += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
    if ((byte & 0x80) != 0) {
      break;
    }
  }
  return out;
}

// A disk whose first track is shorter than the image's place for it: what follows moves up.
class ShortTrackSource : public Source {
public:
  ShortTrackSource(std::shared_ptr<const Source> whole, std::uint64_t first_track, std::uint64_t missing)
      : whole_(std::move(whole)), first_track_(first_track), missing_(missing) {}
  [[nodiscard]] std::uint64_t size() const override { return whole_->size() - missing_; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    bool good = true;
    if (offset < first_track_) {
      const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), first_track_ - offset));
      good = whole_->read(offset, out.first(count));
      offset += count;
      out = out.subspan(count);
    }
    return out.empty() ? good : whole_->read(offset + missing_, out) && good;
  }
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override {
    return whole_->where(offset < first_track_ ? offset : offset + missing_);
  }

private:
  std::shared_ptr<const Source> whole_;
  std::uint64_t first_track_, missing_; // bytes
};

class Rbf : public FilingSystem {
public:
  explicit Rbf(std::shared_ptr<const Source> source) : source_(std::move(source)) {
    head_ = sector(0);
    total_ = be24(head_, 0);
    map_bytes_ = be16(head_, 4);
    cluster_ = be16(head_, 6);
    top_ = be24(head_, 8);
  }

  // The disk's numbers agree, and the top directory begins as every one does.
  [[nodiscard]] bool plausible() const {
    if (total_ == 0 || cluster_ == 0 || (cluster_ & (cluster_ - 1)) != 0 || top_ == 0 || top_ >= total_) {
      return false;
    }
    if (std::uint64_t{map_bytes_} * 8 * cluster_ < total_) {
      return false;
    }
    const auto descriptor = sector(top_);
    const auto pieces = runs(descriptor);
    if ((descriptor[0] & kDirectory) == 0 || !pieces || pieces->empty()) {
      return false;
    }
    const auto first = source_->bytes(pieces->front().first * kSector, 2 * kEntrySize);
    return first[0] == '.' && first[1] == ('.' | 0x80) && first[kEntrySize] == ('.' | 0x80);
  }

  // The top directory's entries that lead to no descriptor: what tells whether the sectors are where they should be.
  [[nodiscard]] int lost_entries() const {
    int lost = 0;
    const auto entries = directory(top_);
    for (std::size_t at = 2 * kEntrySize; at + kEntrySize <= entries.size(); at += kEntrySize) {
      if (entries[at] == 0) {
        continue;
      }
      const auto where = be24(entries, at + kEntryDescriptor);
      if (where == 0 || where >= total_) {
        ++lost;
        continue;
      }
      const auto descriptor = sector(where);
      const auto pieces = runs(descriptor);
      std::uint64_t room = 0;
      for (const auto& run : pieces.value_or(std::vector<Run>{})) {
        room += run.count * kSector;
      }
      const bool sound = pieces && descriptor[8] != 0 && be32(descriptor, 9) <= room;
      lost += sound ? 0 : 1;
    }
    return lost;
  }

  [[nodiscard]] std::string name() const override { return "OS-9 (RBF)"; }
  [[nodiscard]] std::string label() const override { return letters(std::span(head_).subspan(0x1F, 32)); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return free_sectors(map()) * kSector;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder = nullptr) const override {
    std::vector<FileEntry> out;
    const auto entries = directory(folder == nullptr ? top_ : folder->where);
    for (std::size_t at = 2 * kEntrySize; at + kEntrySize <= entries.size(); at += kEntrySize) {
      const auto e = std::span(entries).subspan(at, kEntrySize);
      if (e[0] == 0) {
        continue;
      }
      FileEntry f;
      f.name = letters(e.first(kEntryDescriptor));
      f.where = be24(e, kEntryDescriptor);
      f.more = at;
      if (f.where != 0 && f.where < total_) {
        const auto descriptor = sector(f.where);
        f.folder = (descriptor[0] & kDirectory) != 0;
        f.size = f.folder ? 0 : be32(descriptor, 9);
        f.attributes = attributes(descriptor[0]);
        f.date = date(descriptor);
        if (!f.folder && f.size > 2) {
          if (const auto pieces = runs(descriptor); pieces && !pieces->empty()) {
            f.kind = is_module(source_->bytes(pieces->front().first * kSector, 2)) ? "module" : "";
          }
        }
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    if (file.where == 0 || file.where >= total_) {
      return {{}, {}, "its description is past the end of the disk"};
    }
    return contents(sector(file.where));
  }

  // ---- changing it ----

  [[nodiscard]] bool can_change() const override { return cluster_ == 1; } // (no floppy has larger ones)

  std::string add(EditSource& disk, const FileEntry* folder, const NewFile& file) const override {
    return enter(disk, folder, file.name, file.bytes, is_module(file.bytes) ? kProgramAttributes : kDataAttributes,
                 file.date);
  }

  std::string make_folder(EditSource& disk, const FileEntry* folder, std::string_view name) const override {
    constexpr std::size_t kFirstEntries = 2; // ".." and ".", filled in once the descriptor has a place
    return enter(disk, folder, name, std::vector<std::uint8_t>(kFirstEntries * kEntrySize), kFolderAttributes, {});
  }

  void remove(EditSource& disk, const FileEntry* folder, const FileEntry& file) const override {
    auto descriptor = sector(file.where);
    const auto pieces = runs(descriptor);
    if (!pieces) {
      throw std::runtime_error("the file's list of sectors is damaged, so deleting it isn't safe");
    }
    if (descriptor[8] > 1) { // another directory has it too
      --descriptor[8];
      disk.write(*source_, file.where * kSector, descriptor);
    } else {
      auto map = this->map();
      set_free(map, file.where, true);
      for (const auto& run : *pieces) {
        for (auto s = run.first; s < run.first + run.count; ++s) {
          set_free(map, s, true);
        }
      }
      disk.write(*source_, kSector, map);
    }
    write_entry(disk, sector(folder == nullptr ? top_ : folder->where), file.more, std::array<std::uint8_t, 1>{0});
  }

  std::string rename(EditSource& disk, const FileEntry* folder, const FileEntry& file,
                     std::string_view name) const override {
    const auto wanted = new_name(folder, name, &file);
    write_entry(disk, sector(folder == nullptr ? top_ : folder->where), file.more,
                entry_of(wanted, file.where));
    return wanted;
  }

  // ---- looking it over ----

  [[nodiscard]] bool can_check() const override { return cluster_ == 1; }
  void check(Faults& faults) const override {
    if (!can_check()) { // a bit of its map stands for several sectors
      return;
    }
    BlockUse use(total_, "sector");
    use.reserve(0, 1 + (map_bytes_ + kSector - 1) / kSector);
    if (const auto boot = be24(head_, 0x15); boot != 0) { // what the ROM loads; no directory need have it
      use.reserve(boot, (be16(head_, 0x18) + kSector - 1) / kSector);
    }
    std::set<std::uint64_t> seen;
    check_file(faults, use, seen, top_, {});
    use.note_shared(faults, true);
    // FORMAT keeps the rest of the first track, up to the top directory, whatever is there.
    const auto kept = [&](std::uint64_t n) { return n < top_ && !use.taken(n); };
    if (!faults.mended() && use.compare_map(faults, 0, total_, [&, map = map()](std::uint64_t n) {
          return kept(n) || is_free(map, n);
        })) {
      auto map = this->map();
      for (std::uint64_t n = 0; n < total_; ++n) {
        if (!kept(n)) {
          set_free(map, n, !use.taken(n));
        }
      }
      faults.disk().write(*source_, kSector, map);
    }
  }

private:
  using Bytes = std::vector<std::uint8_t>;

  // A file or a directory and what is in it. `seen`: the descriptors met, as two directories may have one file.
  void check_file(Faults& faults, BlockUse& use, std::set<std::uint64_t>& seen, std::uint64_t where,
                  const std::string& path) const {
    if (where == 0 || where >= total_) {
      faults.add(path, "its description is past the end of the disk");
      return;
    }
    if (!seen.insert(where).second) {
      return;
    }
    const auto descriptor = sector(where);
    (void)use.claim(where, path);
    const auto pieces = runs(descriptor);
    if (!pieces) {
      faults.add(path, "its list of sectors leads off the disk");
      return;
    }
    std::uint64_t room = 0;
    for (const auto& run : *pieces) {
      room += run.count * kSector;
      for (auto n = run.first; n < run.first + run.count; ++n) {
        if (!use.is_own(n)) { // the boot file has the sectors that the disk's head names too
          (void)use.claim(n, path);
        }
      }
    }
    if (be32(descriptor, 9) > room) {
      faults.add(path, "the disk has less of it than its length says");
    }
    if ((descriptor[0] & kDirectory) == 0) {
      return;
    }
    const auto entries = directory(where);
    for (std::size_t at = 2 * kEntrySize; at + kEntrySize <= entries.size(); at += kEntrySize) {
      const auto entry = std::span(entries).subspan(at, kEntrySize);
      if (entry[0] != 0) {
        check_file(faults, use, seen, be24(entry, kEntryDescriptor),
                   (path.empty() ? "" : path + "/") + letters(entry.first(kEntryDescriptor)));
      }
    }
  }

  [[nodiscard]] Sector sector(std::uint64_t number) const {
    Sector out{};
    (void)source_->read(number * kSector, out);
    return out;
  }
  [[nodiscard]] static bool is_module(std::span<const std::uint8_t> bytes) {
    return bytes.size() > 1 && bytes[0] == 0x87 && bytes[1] == 0xCD;
  }

  // The runs of a file; nothing if one leads off the disk.
  [[nodiscard]] std::optional<std::vector<Run>> runs(const Sector& descriptor) const {
    std::vector<Run> out;
    for (std::size_t n = 0; n < kRuns; ++n) {
      const Run run{be24(descriptor, kRunsAt + n * kRunSize), be16(descriptor, kRunsAt + n * kRunSize + 3)};
      if (run.count == 0) {
        break;
      }
      if (run.first == 0 || run.first + run.count > total_) {
        return std::nullopt;
      }
      out.push_back(run);
    }
    return out;
  }

  [[nodiscard]] FileData contents(const Sector& descriptor) const {
    FileData data;
    const auto pieces = runs(descriptor);
    if (!pieces) {
      data.problem = "its list of sectors leads off the disk";
      return data;
    }
    std::uint64_t left = be32(descriptor, 9);
    for (const auto& run : *pieces) {
      const auto count = std::min(left, run.count * kSector);
      if (count == 0) {
        break;
      }
      auto part = read_run(*source_, run.first * kSector, count);
      for (const auto& bad : part.bad) {
        data.bad.push_back({data.bytes.size() + bad.offset, bad.length});
      }
      if (data.problem.empty()) {
        data.problem = part.problem;
      }
      data.bytes.insert(data.bytes.end(), part.bytes.begin(), part.bytes.end());
      left -= count;
    }
    if (left != 0 && data.problem.empty()) {
      data.problem = "the disk has less of it than its length says";
    }
    return data;
  }
  [[nodiscard]] Bytes directory(std::uint64_t descriptor) const {
    const auto d = sector(descriptor);
    return be32(d, 9) > kLargestDirectory ? Bytes{} : contents(d).bytes;
  }

  [[nodiscard]] static std::string attributes(std::uint8_t bits) {
    constexpr std::string_view kLetters = "dsewrewr"; // as the system's own "attr" shows them
    std::string out(kLetters);
    for (std::size_t i = 0; i < out.size(); ++i) {
      if ((bits & (0x80 >> i)) == 0) {
        out[i] = '-';
      }
    }
    return out;
  }
  [[nodiscard]] static std::string date(const Sector& d) {
    if (d[4] < 1 || d[4] > 12 || d[5] < 1 || d[5] > 31 || d[6] > 23 || d[7] > 59) {
      return {};
    }
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}:00", 1900 + d[3], d[4], d[5], d[6], d[7]);
  }
  static void set_date(Sector& d, std::string_view date) {
    if (date.size() < 16) {
      return;
    }
    const auto number = [&](std::size_t at, std::size_t count) {
      unsigned value = 0;
      for (const char c : date.substr(at, count)) {
        value = value * 10 + static_cast<unsigned>(c >= '0' && c <= '9' ? c - '0' : 0);
      }
      return value;
    };
    const auto year = number(0, 4);
    if (year < 1900 || year > 1900 + 255) {
      return;
    }
    const std::array<unsigned, 5> parts = {year - 1900, number(5, 2), number(8, 2), number(11, 2), number(14, 2)};
    for (std::size_t i = 0; i < parts.size(); ++i) {
      d[3 + i] = static_cast<std::uint8_t>(parts[i]);
    }
    std::copy_n(d.begin() + 3, 3, d.begin() + 13);
  }

  // ---- the map ----

  [[nodiscard]] Bytes map() const { return source_->bytes(kSector, map_bytes_); }
  [[nodiscard]] static bool is_free(const Bytes& map, std::uint64_t bit) {
    return bit / 8 < map.size() && (map[static_cast<std::size_t>(bit / 8)] & (0x80 >> (bit % 8))) == 0;
  }
  static void set_free(Bytes& map, std::uint64_t bit, bool free) {
    auto& byte = map.at(static_cast<std::size_t>(bit / 8));
    const auto mask = static_cast<std::uint8_t>(0x80 >> (bit % 8));
    byte = static_cast<std::uint8_t>(free ? byte & ~mask : byte | mask);
  }
  [[nodiscard]] std::uint64_t free_sectors(const Bytes& map) const {
    std::uint64_t free = 0;
    for (std::uint64_t bit = 0; bit < total_ / cluster_; ++bit) {
      free += is_free(map, bit) ? cluster_ : 0;
    }
    return free;
  }
  // Room for `wanted` sectors, taken from the map: the first run that holds them all, or else the largest there are.
  [[nodiscard]] std::vector<Run> allocate(Bytes& map, std::uint64_t wanted) const {
    constexpr std::uint64_t kLongest = 0xFFFF;
    const auto last = std::min<std::uint64_t>(total_, source_->size() / kSector);
    std::vector<Run> out;
    while (wanted != 0) {
      Run best;
      Run hole;
      for (std::uint64_t s = 1; s <= last && best.count < wanted; ++s) {
        if (s < last && is_free(map, s) && hole.count < kLongest) {
          hole = hole.count == 0 ? Run{s, 1} : Run{hole.first, hole.count + 1};
          if (hole.count > best.count) {
            best = hole;
          }
        } else {
          hole = {};
        }
      }
      if (best.count == 0) {
        throw std::runtime_error("there isn't room for it on the disk");
      }
      best.count = std::min(best.count, wanted);
      for (auto s = best.first; s < best.first + best.count; ++s) {
        set_free(map, s, false);
      }
      wanted -= best.count;
      out.push_back(best);
    }
    return out;
  }
  static void set_runs(Sector& descriptor, const std::vector<Run>& pieces) {
    if (pieces.size() > kRuns) {
      throw std::runtime_error("the disk's free space is in too many pieces for it");
    }
    for (std::size_t n = 0; n < pieces.size(); ++n) {
      put(descriptor, kRunsAt + n * kRunSize, 3, pieces[n].first);
      put(descriptor, kRunsAt + n * kRunSize + 3, 2, pieces[n].count);
    }
  }

  // ---- the directories ----

  // What a name may have in it: letters, figures and three marks, a letter first; no other file's in its folder,
  // capitals or not.
  [[nodiscard]] std::string new_name(const FileEntry* folder, std::string_view wanted, const FileEntry* but) const {
    auto name = plain_letters(wanted, "");
    for (auto& c : name) {
      const bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
      if (!letter && c != '.' && c != '$') {
        c = '_';
      }
    }
    const char first = name.empty() ? '0' : name[0];
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z'))) {
      name.insert(0, "f");
    }
    name.resize(std::min(name.size(), kNameLetters));
    for (const auto& f : list(folder)) {
      if (upper(f.name) == upper(name) && (but == nullptr || f.more != but->more)) {
        throw std::runtime_error("there is a file named \"" + f.name + "\" in that folder already");
      }
    }
    return name;
  }
  [[nodiscard]] static std::array<std::uint8_t, kEntrySize> entry_of(std::string_view name, std::uint64_t descriptor) {
    std::array<std::uint8_t, kEntrySize> e{};
    std::ranges::copy(name, e.begin());
    e[name.size() - 1] |= 0x80;
    put(e, kEntryDescriptor, 3, descriptor);
    return e;
  }
  // Writes at `at` in a directory's file (within one entry, which no sector's end cuts in two).
  void write_entry(EditSource& disk, const Sector& descriptor, std::uint64_t at,
                   std::span<const std::uint8_t> bytes) const {
    for (const auto& run : runs(descriptor).value_or(std::vector<Run>{})) {
      if (at < run.count * kSector) {
        disk.write(*source_, run.first * kSector + at, bytes);
        return;
      }
      at -= run.count * kSector;
    }
    throw std::runtime_error("the folder's own list of sectors is damaged");
  }

  // A new file or folder: its descriptor, its contents and its entry.
  std::string enter(EditSource& disk, const FileEntry* folder, std::string_view wanted, Bytes data,
                    std::uint8_t attributes, std::string_view date) const {
    const auto name = new_name(folder, wanted, nullptr);
    const auto parent = folder == nullptr ? top_ : folder->where;
    auto map = this->map();
    const auto place = allocate(map, 1).front().first;
    const bool is_folder = (attributes & kDirectory) != 0;
    if (is_folder) {
      std::ranges::copy(entry_of("..", parent), data.begin());
      std::ranges::copy(entry_of(".", place), data.begin() + kEntrySize);
    }
    const auto pieces = allocate(map, (data.size() + kSector - 1) / kSector);
    Sector descriptor{};
    descriptor[0] = attributes;
    descriptor[8] = 1;
    put(descriptor, 9, 4, data.size());
    set_date(descriptor, date);
    set_runs(descriptor, pieces);
    disk.write(*source_, place * kSector, descriptor);
    std::size_t done = 0;
    for (const auto& run : pieces) {
      Bytes sectors(static_cast<std::size_t>(run.count * kSector));
      const auto count = std::min(sectors.size(), data.size() - done);
      std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(done), count, sectors.begin());
      disk.write(*source_, run.first * kSector, sectors);
      done += count;
    }

    // the entry: a deleted one's place, or after the last, in more sectors if need be
    auto directory_descriptor = sector(parent);
    const auto entries = directory(parent);
    std::uint64_t at = 2 * kEntrySize;
    while (at + kEntrySize <= entries.size() && entries[static_cast<std::size_t>(at)] != 0) {
      at += kEntrySize;
    }
    if (at + kEntrySize > entries.size()) {
      auto own = runs(directory_descriptor);
      if (!own) {
        throw std::runtime_error("the folder's own list of sectors is damaged");
      }
      std::uint64_t room = 0;
      for (const auto& run : *own) {
        room += run.count * kSector;
      }
      if (at + kEntrySize > room) {
        for (const auto& more : allocate(map, std::clamp<std::uint64_t>(free_sectors(map), 1, kGrowth))) {
          if (!own->empty() && own->back().first + own->back().count == more.first) {
            own->back().count += more.count;
          } else {
            own->push_back(more);
          }
          disk.write(*source_, more.first * kSector, Bytes(static_cast<std::size_t>(more.count * kSector)));
        }
        set_runs(directory_descriptor, *own);
      }
      put(directory_descriptor, 9, 4, at + kEntrySize);
      disk.write(*source_, parent * kSector, directory_descriptor);
    }
    write_entry(disk, directory_descriptor, at, entry_of(name, place));
    disk.write(*source_, kSector, map);
    return name;
  }

  std::shared_ptr<const Source> source_;
  Sector head_{};
  std::uint64_t total_ = 0; // sectors
  std::size_t map_bytes_ = 0;
  std::uint64_t cluster_ = 1; // sectors to a bit of the map
  std::uint64_t top_ = 0;     // the top directory's descriptor
};

} // namespace

std::unique_ptr<FilingSystem> open_os9_rbf(std::shared_ptr<const Source> source) {
  auto files = std::make_unique<Rbf>(source);
  if (!files->plausible()) {
    files = nullptr;
  }
  // sectors fewer than the image's by less than a track: the first track may be the short one
  constexpr std::size_t kSectorsAt = 0, kTrackSectorsAt = 0x11;
  const auto head = source->bytes(0, kSector);
  const std::uint64_t whole = source->size() / kSector;
  const std::uint64_t counted = be24(head, kSectorsAt);
  const std::uint64_t track = be16(head, kTrackSectorsAt);
  if (track != 0 && whole % track == 0 && counted < whole && whole - counted < track) {
    const auto missing = whole - counted;
    auto moved = std::make_unique<Rbf>(
        std::make_shared<ShortTrackSource>(std::move(source), (track - missing) * kSector, missing * kSector));
    if (moved->plausible() && (files == nullptr || moved->lost_entries() < files->lost_entries())) {
      return moved;
    }
  }
  return files;
}

} // namespace vitrine::media

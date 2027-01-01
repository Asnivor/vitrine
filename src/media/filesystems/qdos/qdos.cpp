// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <format>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

// The Sinclair QL's files: QDOS's and SMSQ/E's floppies ("QL5A", "QL5B") and microdrive cartridges. A file is a number,
// and its blocks are wherever the map says that number is; file 0 is the directory, an entry of 64 bytes for each file
// in order of number. A file starts with an entry of its own: on a cartridge a copy, which also says what sort of file
// it is; on a floppy the name alone. From the QL's Technical Guide, the disks themselves, and what a QL and its Trump
// Card write.
//
// A cartridge's map is the data of its sector 0, two bytes for each sector: its file and block. Each sector says the
// same of itself, but a deleted file's go on doing so, so the map is what counts.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 512;
constexpr std::size_t kEntry = 64;
constexpr unsigned kFree = 0xFD, kMissing = 0xFF, kMap = 0xF8;
constexpr std::size_t kFloppyMap = 96; // where a floppy's map starts, after what the disk says of itself
constexpr std::size_t kLetters = 36;
// Where the parts of a cartridge's sector are in an image: QLAY's
constexpr std::size_t kLength = 686, kHeader = 12, kBlock = 40, kData = 52;
constexpr std::uint8_t kFolder = 0xFF;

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
    const std::uint64_t total = be16(h, 24);
    track_ = be16(h, 26);
    cylinder_ = be16(h, 28);
    group_ = be16(h, 32);
    skew_ = be16(h, 38);
    if (total == 0 || track_ == 0 || cylinder_ < track_ || cylinder_ > 2 * track_ || group_ == 0 ||
        total * kSector > source_->size()) {
      return false;
    }
    order_ = source_->bytes(40, static_cast<std::size_t>(cylinder_));
    units_ = static_cast<std::size_t>(total / group_);
    for (std::uint64_t n = 0; n * kSector < kFloppyMap + units_ * 3; ++n) {
      const auto part = source_->bytes(floppy_sector(n), kSector);
      map_.insert(map_.end(), part.begin(), part.end());
    }
    read_map();
    label_ = text(std::span(h).subspan(4, 10));
    directory_size_ = be16(h, 34) * kSector + be16(h, 36);
    name_ = mark == "QL5A" ? "QDOS" : "QDOS (high density)";
    return true;
  }

  // A cartridge as QLAY's image has it: each sector's header, its block's header, and its data.
  bool open_cartridge() {
    if (source_->size() % kLength != 0) {
      return false;
    }
    cartridge_ = true;
    group_ = 1;
    units_ = 256;
    starts_.assign(units_, kNowhere);
    std::vector<std::uint8_t> own(units_ * 2, kMissing); // what the sectors say of themselves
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
      const std::size_t number = s[kHeader + 1];
      if (starts_[number] == kNowhere) {
        starts_[number] = at;
        own[number * 2] = s[kBlock];
        own[number * 2 + 1] = s[kBlock + 1];
      }
    }
    if (starts_[0] != kNowhere) {
      map_ = source_->bytes(starts_[0] + kData, kSector);
    }
    mapped_ = !map_.empty() && map_[0] == kMap;
    if (!mapped_) { // spoilt: the sectors' own word has to do
      map_ = own;
    }
    read_map();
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
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = 0;
    for (std::size_t u = 0; u < units_; ++u) {
      free += is_free(map_, u) ? group_ * kSector : 0;
    }
    return free;
  }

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
      f.more = at;
      const auto number = be16(e, 58); // SMSQ/E's; older disks go by the entry's place
      f.where =
          folder != nullptr ? (number != 0 ? number : at / kEntry) : (f.folder && number != 0 ? number : at / kEntry);
      auto type = e[5];
      auto space = be32(e, 6);
      if (const auto first = blocks_.find({static_cast<unsigned>(f.where), 0}); cartridge_ && first != blocks_.end()) {
        const auto copy = source_->bytes(first->second, kEntry); // only the file's own copy says it there
        type = copy[5];
        space = be32(copy, 6);
      }
      if (f.folder) {
        f.comment = whole + "_";
      } else if (type == 1) {
        f.kind = std::format("program, data space {}", space);
      } else if (type == 2) {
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

  [[nodiscard]] bool can_change() const override { return !cartridge_ || mapped_; }

  std::string add(EditSource& disk, const FileEntry* in, const NewFile& file) const override {
    const auto name = new_name(file.name, {}, in);
    auto top = blocks(0, directory_size_).bytes;
    auto d = in != nullptr ? blocks(static_cast<unsigned>(in->where), in->size + kEntry).bytes : top;
    std::size_t at = kEntry;
    while (at + kEntry <= d.size() && taken(d, at)) {
      at += kEntry;
    }
    if (at / kEntry >= (cartridge_ ? 0xF0u : 0xF00u)) {
      throw std::runtime_error("the disk holds no more files");
    }
    d.resize(std::max(d.size(), at + kEntry));
    const auto number = in != nullptr ? free_number(top, d) : static_cast<unsigned>(at / kEntry);

    std::vector<std::uint8_t> copy(kEntry);
    put_be32(copy, 0, file.bytes.size() + kEntry);
    unsigned space = 0;
    if (std::sscanf(file.kind.c_str(), "program, data space %u", &space) == 1) {
      copy[5] = 1;
      put_be32(copy, 6, space);
    } else if (file.kind == "relocatable") {
      copy[5] = 2;
    }
    const auto stored = in != nullptr ? in->comment + name : name;
    put_name(copy, stored);
    auto entry = copy;
    put_be32(entry, 52, seconds_of(file.date));
    if (be16(top, kEntry + 58) != 0) {
      put_be16(entry, 58, number); // SMSQ/E keeps it there
    }
    std::ranges::copy(entry, d.begin() + static_cast<std::ptrdiff_t>(at));
    if (!cartridge_) {
      std::ranges::fill(std::span(copy).first(14), std::uint8_t{0});
      put_be32(copy, 0, kEntry);
    }
    copy.insert(copy.end(), file.bytes.begin(), file.bytes.end());
    Change change(*this);
    change.store(disk, number, copy);
    if (in != nullptr) {
      put_be32(d, 0, d.size());
      change.store(disk, static_cast<unsigned>(in->where), d);
      put_be32(top, static_cast<std::size_t>(in->more), d.size());
    }
    change.save(disk, in != nullptr ? top : d);
    return name;
  }

  void remove(EditSource& disk, const FileEntry* in, const FileEntry& file) const override {
    if (in == nullptr && file.folder) {
      throw std::runtime_error("Vitrine can't change folders on a QL's floppies yet");
    }
    auto top = blocks(0, directory_size_).bytes;
    auto d = in != nullptr ? blocks(static_cast<unsigned>(in->where), in->size + kEntry).bytes : top;
    std::ranges::fill(std::span(d).subspan(static_cast<std::size_t>(file.more), kEntry), std::uint8_t{0});
    Change change(*this);
    change.release(static_cast<unsigned>(file.where));
    if (in != nullptr) {
      while (d.size() > kEntry) {
        const auto tail = d.size() - kEntry;
        if (taken(d, tail)) {
          break;
        }
        d.resize(tail);
      }
      put_be32(d, 0, d.size());
      change.store(disk, static_cast<unsigned>(in->where), d);
      put_be32(top, static_cast<std::size_t>(in->more), d.size());
    }
    change.save(disk, in != nullptr ? top : d);
  }

  std::string rename(EditSource& disk, const FileEntry* in, const FileEntry& file,
                     std::string_view wanted) const override {
    if (in == nullptr && file.folder) {
      throw std::runtime_error("Vitrine can't change folders on a QL's floppies yet");
    }
    const auto name = new_name(wanted, file.name, in);
    auto top = blocks(0, directory_size_).bytes;
    auto d = in != nullptr ? blocks(static_cast<unsigned>(in->where), in->size + kEntry).bytes : top;
    const auto stored = in != nullptr ? in->comment + name : name;
    put_name(std::span(d).subspan(static_cast<std::size_t>(file.more), kEntry), stored);
    Change change(*this);
    const auto number = static_cast<unsigned>(file.where);
    auto first = blocks(number, kSector);
    if (first.whole()) {
      put_name(first.bytes, stored);
      change.store(disk, number, first.bytes);
    }
    if (in != nullptr) {
      change.store(disk, static_cast<unsigned>(in->where), d);
    }
    change.save(disk, in != nullptr ? top : d);
    return name;
  }

  [[nodiscard]] bool can_check() const override { return !cartridge_ || mapped_; }

  // The map says whose each unit is, so what can be wrong is a unit of no file's, or two for one place in a file.
  void check(Faults& faults) const override {
    std::set<unsigned> files{0};
    bool broken = false;
    look_at(nullptr, files, faults, broken);

    std::vector<std::size_t> lost;
    std::set<std::pair<unsigned, unsigned>> seen;
    std::uint64_t free = 0;
    for (std::size_t u = 0; u < units(); ++u) {
      const auto whose = owner(map_, u);
      if (is_free(map_, u)) {
        free += group_;
      } else if (whose.first < (cartridge_ ? 0xF0u : 0xF00u) &&
                 (!files.contains(whose.first) || !seen.insert(whose).second)) {
        lost.push_back(u);
      }
    }
    bool write = false;
    if (!lost.empty()) {
      const std::string what = cartridge_ ? "sector" : "group";
      write = faults.add_minor({},
                               std::format("{} {}{} marked as used, but no file has {}", lost.size(), what,
                                           lost.size() == 1 ? " is" : "s are", lost.size() == 1 ? "it" : "them"),
                               broken ? "" : "marked as free; what is there stays until something is saved there");
    }
    if (!cartridge_ && be16(map_, 20) != free) {
      write = faults.add_minor({}, std::format("it says that {} sectors are free, but {} are", be16(map_, 20), free),
                               "the free sectors are counted again") ||
              write;
    }
    if (write) {
      Change change(*this);
      if (!broken) {
        change.release_units(lost);
      }
      auto directory = blocks(0, directory_size_).bytes;
      change.save(faults.disk(), directory);
    }
  }

private:
  static constexpr std::uint64_t kNowhere = ~std::uint64_t{0};

  // Where a floppy's sector is: the order of a cylinder's has the side in bit 7 and the sector in the rest, and each
  // cylinder starts `skew_` later.
  [[nodiscard]] std::uint64_t floppy_sector(std::uint64_t sector) const {
    const auto c = sector / cylinder_;
    const auto o = order_[static_cast<std::size_t>(sector % cylinder_)];
    return (c * cylinder_ + ((o & 0x80) != 0 ? track_ : 0) + ((o & 0x7F) + c * skew_) % track_) * kSector;
  }
  // The map's unit is a floppy's group of sectors or a cartridge's sector.
  [[nodiscard]] std::uint64_t place(std::size_t unit, std::uint64_t n) const {
    return cartridge_ ? starts_[unit] + kData : floppy_sector(unit * group_ + n);
  }
  [[nodiscard]] std::pair<unsigned, unsigned> owner(std::span<const std::uint8_t> map, std::size_t unit) const {
    if (cartridge_) {
      return {map[unit * 2], map[unit * 2 + 1]};
    }
    const auto m = map.subspan(kFloppyMap + unit * 3, 3);
    return {static_cast<unsigned>(m[0]) << 4 | m[1] >> 4, (m[1] & 15u) << 8 | m[2]};
  }
  [[nodiscard]] bool is_free(std::span<const std::uint8_t> map, std::size_t unit) const {
    const auto file = owner(map, unit).first;
    return cartridge_ ? file == kFree && starts_[unit] != kNowhere : file >> 4 == kFree;
  }
  void read_map() {
    // the last pair of a cartridge's map is the sector that was taken last
    for (std::size_t u = 0; u < (cartridge_ && mapped_ ? units_ - 1 : units_); ++u) {
      const auto [file, block] = owner(map_, u);
      if (is_free(map_, u) || (cartridge_ && (file >= 0xF0 || starts_[u] == kNowhere))) {
        continue;
      }
      for (std::uint64_t n = 0; n < group_; ++n) {
        blocks_.try_emplace({file, block * group_ + n}, place(u, n));
      }
    }
  }

  class Change {
  public:
    explicit Change(const Qdos& on) : on_(on), map_(on.map_) {
      for (std::size_t u = 0; u < on.units(); ++u) {
        if (!on.is_free(map_, u)) {
          units_.try_emplace(on.owner(map_, u), u);
        }
      }
    }

    // Writes a file's bytes, in the units that it has and as many more as it needs.
    void store(EditSource& disk, unsigned file, std::span<const std::uint8_t> bytes) {
      for (std::size_t n = 0; n * kSector < bytes.size(); ++n) {
        const auto block = static_cast<unsigned>(n / on_.group_);
        auto there = units_.find({file, block});
        if (there == units_.end()) {
          there = units_.emplace(std::pair(file, block), take(file, block)).first;
        }
        std::vector<std::uint8_t> data(kSector);
        const auto part = bytes.subspan(n * kSector);
        std::ranges::copy(part.first(std::min(part.size(), kSector)), data.begin());
        write(disk, there->second, n % on_.group_, file, block, data);
      }
    }
    void release(unsigned file) {
      for (std::size_t u = 0; u < on_.units(); ++u) {
        if (on_.owner(map_, u).first == file && !on_.is_free(map_, u)) {
          set(u, on_.cartridge_ ? kFree : kFree << 4 | 15, on_.cartridge_ ? 0 : 0xFFF);
        }
      }
    }
    // Writes the directory and the map.
    void save(EditSource& disk, std::span<std::uint8_t> directory) {
      if (on_.cartridge_) {
        put_be32(directory, 0, directory.size());
        store(disk, 0, directory);
        write(disk, 0, 0, 0x80, 0, map_);
        return;
      }
      store(disk, 0, directory);
      std::size_t free = 0;
      for (std::size_t u = 0; u < on_.units(); ++u) {
        free += on_.is_free(map_, u) ? 1 : 0;
      }
      put_be32(map_, 16, be32(map_, 16) + std::uint64_t{1}); // by which a QL knows that the disk has changed
      put_be16(map_, 20, free * on_.group_);
      put_be16(map_, 34, directory.size() / kSector);
      put_be16(map_, 36, directory.size() % kSector);
      for (std::size_t n = 0; n * kSector < map_.size(); ++n) {
        disk.write(*on_.source_, on_.floppy_sector(n), std::span(map_).subspan(n * kSector, kSector));
      }
    }

    void release_units(const std::vector<std::size_t>& units) {
      for (const auto u : units) {
        set(u, on_.cartridge_ ? kFree : kFree << 4 | 15, on_.cartridge_ ? 0 : 0xFFF);
      }
    }

  private:
    void set(std::size_t unit, unsigned file, unsigned block) {
      if (on_.cartridge_) {
        map_[unit * 2] = static_cast<std::uint8_t>(file);
        map_[unit * 2 + 1] = static_cast<std::uint8_t>(block);
        return;
      }
      const auto m = std::span(map_).subspan(kFloppyMap + unit * 3, 3);
      m[0] = static_cast<std::uint8_t>(file >> 4);
      m[1] = static_cast<std::uint8_t>(file << 4 | block >> 8);
      m[2] = static_cast<std::uint8_t>(block);
    }
    std::size_t take(unsigned file, unsigned block) {
      // The numbers fall along a cartridge's tape, and the QL leaves twelve sectors between two of a file's.
      constexpr std::size_t kApart = 13;
      const auto count = on_.units();
      const std::size_t last = on_.cartridge_ ? be16(map_, kSector - 2) / 2u : 0;
      for (std::size_t n = 0; n < count; ++n) {
        const auto unit = on_.cartridge_ ? (last + 2 * count - kApart - n) % count : n;
        if (on_.is_free(map_, unit)) {
          set(unit, file, block);
          if (on_.cartridge_) {
            put_be16(map_, kSector - 2, unit * 2);
          }
          return unit;
        }
      }
      throw std::runtime_error(on_.cartridge_ ? "there isn't enough room on the cartridge"
                                              : "there isn't enough room on the disk");
    }
    void write(EditSource& disk, std::size_t unit, std::size_t n, unsigned file, unsigned block,
               std::span<const std::uint8_t> data) const {
      disk.write(*on_.source_, on_.place(unit, n), data);
      if (!on_.cartridge_) {
        return;
      }
      const auto sum = [](std::span<const std::uint8_t> of) {
        unsigned total = 0x0F0F;
        for (const auto b : of) {
          total += b;
        }
        return total & 0xFFFF;
      };
      std::array<std::uint8_t, 4> header{static_cast<std::uint8_t>(file), static_cast<std::uint8_t>(block), 0, 0};
      put_le16(header, 2, sum(std::span(header).first(2)));
      disk.write(*on_.source_, on_.starts_[unit] + kBlock, header);
      std::array<std::uint8_t, 2> after{};
      put_le16(after, 0, sum(data));
      disk.write(*on_.source_, on_.starts_[unit] + kData + kSector, after);
    }

    const Qdos& on_;
    std::vector<std::uint8_t> map_;
    std::map<std::pair<unsigned, unsigned>, std::size_t> units_;
  };

  // The numbers of all files and folders, and whether each file has all its blocks.
  void look_at(const FileEntry* folder, std::set<unsigned>& files, Faults& faults, bool& broken) const {
    for (const auto& file : list(folder)) {
      const auto number = static_cast<unsigned>(file.where);
      if (!files.insert(number).second) {
        continue;
      }
      for (std::uint64_t n = 0; n * kSector < file.size + kEntry; ++n) {
        if (!blocks_.contains({number, n})) {
          faults.add(file.name, "a part of it isn't there");
          broken = true;
          break;
        }
      }
      if (file.folder) {
        look_at(&file, files, faults, broken);
      }
    }
  }
  // How many the map has, but for a cartridge's last pair.
  [[nodiscard]] std::size_t units() const { return cartridge_ ? units_ - 1 : units_; }
  [[nodiscard]] static bool taken(std::span<const std::uint8_t> directory, std::size_t at) {
    return be32(directory, at) >= kEntry && be16(directory, at + 14) != 0;
  }
  [[nodiscard]] bool in_use(std::size_t number) const { return blocks_.contains({static_cast<unsigned>(number), 0}); }
  [[nodiscard]] unsigned free_number(std::span<const std::uint8_t> top, std::span<const std::uint8_t> folder) const {
    const auto maximum = cartridge_ ? 0xF0u : 0xF00u;
    for (unsigned number = 1; number < maximum; ++number) {
      if (in_use(number)) {
        continue;
      }
      bool used = false;
      for (const auto d : {top, folder}) {
        for (std::size_t at = kEntry; at + kEntry <= d.size(); at += kEntry) {
          if (taken(d, at) && be16(d, at + 58) == number) {
            used = true;
          }
        }
      }
      if (!used) {
        return number;
      }
    }
    throw std::runtime_error("the disk holds no more files");
  }
  static void put_name(std::span<std::uint8_t> entry, std::string_view name) {
    std::ranges::fill(entry.subspan(16, kLetters), std::uint8_t{0});
    put_be16(entry, 14, name.size());
    std::ranges::copy(name, entry.begin() + 16);
  }
  // Seconds since 1961 began, as the QL's clock counts; 0 without a date.
  [[nodiscard]] static std::uint64_t seconds_of(const std::string& date) {
    using namespace std::chrono;
    int y = 0;
    unsigned mo = 0, d = 0, h = 0, mi = 0, s = 0;
    if (std::sscanf(date.c_str(), "%4d-%2u-%2u %2u:%2u:%2u", &y, &mo, &d, &h, &mi, &s) < 3 || y < 1961) {
      return 0;
    }
    const auto days = sys_days(year(y) / month(mo) / day(d)) - sys_days(year(1961) / 1 / 1);
    return static_cast<std::uint64_t>(duration_cast<std::chrono::seconds>(days).count()) + h * 3600 + mi * 60 + s;
  }
  // The QL takes capitals and small letters for the same.
  [[nodiscard]] std::string new_name(std::string_view wanted, std::string_view but, const FileEntry* folder) const {
    const auto prefix = folder != nullptr ? folder->comment.size() : 0;
    auto name = plain_letters(wanted, "").substr(0, prefix >= kLetters ? 0 : kLetters - prefix);
    if (name.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    for (const auto& f : list(folder)) {
      if (upper(f.name) == upper(name) && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }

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
  bool cartridge_ = false;
  bool mapped_ = false; // a cartridge whose map is sound
  std::uint64_t track_ = 0, cylinder_ = 0, group_ = 1, skew_ = 0;
  std::vector<std::uint8_t> order_; // of a floppy's sectors
  std::size_t units_ = 0;
  std::vector<std::uint8_t> map_;
  std::vector<std::uint64_t> starts_; // where each of a cartridge's sectors is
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

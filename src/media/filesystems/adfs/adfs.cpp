// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <compare>
#include <cstdio>
#include <format>
#include <stdexcept>
#include <string_view>

// Acorn's Advanced Disc Filing System, and RISC OS's FileCore after it: the Electron's, BBC Master's and Archimedes's
// disks with folders. From Acorn's ADFS User Guide and the RISC OS 3 Programmer's Reference Manual, volume 2, chapter
// "FileCore", with volume 5a for the large directories of RISC OS 4.
//
// - The old map (S, M, L and D disks): each file in one piece, its place a count of 256 bytes. The first two sectors
//   list the free space.
// - The new map (E and F disks and hard disks): the disk in allocation units, and a bit for each, in zones. A piece of
// a
//   file starts with the number of its fragment and ends with a one. A place is a fragment and an offset in it.

namespace vitrine::media {
namespace {

constexpr std::size_t kOldFolder = 0x500; // up to 47 entries
constexpr std::size_t kNewFolder = 0x800; // up to 77
constexpr std::size_t kEntry = 26;

std::string letters(std::span<const std::uint8_t> bytes, std::uint8_t mask) {
  std::string s;
  for (const auto b : bytes) {
    const auto c = static_cast<std::uint8_t>(b & mask);
    if (c == 0 || c == 0x0D) {
      break;
    }
    if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
      s += std::format("{{{:02X}}}", c);
    } else if (c >= 0xA0) { // Latin 1
      s += static_cast<char>(0xC0 | c >> 6);
      s += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      s += static_cast<char>(c);
    }
  }
  return s;
}

std::string trimmed(std::string s) {
  s.erase(s.find_last_not_of(' ') + 1);
  return s;
}

constexpr std::array<std::pair<unsigned, std::string_view>, 20> kTypes = {
    {{0xFFF, "Text"},       {0xFFE, "Command"}, {0xFFD, "Data"},     {0xFFC, "Utility"},  {0xFFB, "BASIC"},
     {0xFFA, "Module"},     {0xFF9, "Sprite"},  {0xFF8, "Program"},  {0xFF7, "BBC font"}, {0xFF6, "Font"},
     {0xFF5, "PostScript"}, {0xFED, "Palette"}, {0xFEC, "Template"}, {0xFEB, "Obey"},     {0xFEA, "Desktop"},
     {0xFCA, "Squash"},     {0xDDC, "Archive"}, {0xAFF, "Draw"},     {0xAF1, "Music"},    {0xADF, "PostScript font"}}};

std::string type_name(unsigned type) {
  const auto it = std::ranges::find(kTypes, type, &std::pair<unsigned, std::string_view>::first);
  return it != kTypes.end() ? std::string(it->second) : std::format("type {:03X}", type);
}

std::optional<unsigned> type_number(std::string_view name) {
  for (const auto& [type, own] : kTypes) {
    if (own == name) {
      return type;
    }
  }
  unsigned type = 0;
  if (name.starts_with("type ") && std::sscanf(std::string(name.substr(5)).c_str(), "%X", &type) == 1) {
    return type & 0xFFF;
  }
  return std::nullopt;
}

class Adfs : public FilingSystem {
public:
  explicit Adfs(std::shared_ptr<const Source> source) : source_(std::move(source)) {}

  // Whether the disk is one, by its folders' marks; finds the root.
  bool open() {
    if (source_->size() < 0x1000) {
      return false;
    }
    return open_new_map() || open_old_map();
  }

  [[nodiscard]] std::string name() const override {
    if (zones_ != 0) {
      return version_ != 0 ? "ADFS (new map, long names)" : "ADFS (new map)";
    }
    return folder_size_ == kNewFolder ? "ADFS (D)" : "ADFS";
  }
  [[nodiscard]] std::string label() const override { return label_; }

  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    if (zones_ == 0) {
      const auto map = source_->bytes(0, 512);
      std::uint64_t sum = 0;
      for (std::size_t at = 0; at < std::min<std::size_t>(map[0x1FE], 0xF6); at += 3) {
        sum += le24(map, 0x100 + at);
      }
      return sum * 256;
    }
    std::uint64_t units = 0;
    for (std::uint64_t zone = 0; zone < zones_; ++zone) {
      std::uint64_t at = 8; // in bits; the first link counts from its own place
      std::uint64_t link = bits(zone, 8, 15);
      while (link != 0) {
        at += link;
        if (at >= end_bit(zone)) {
          break;
        }
        link = bits(zone, at, id_length_);
        units += length_at(zone, at);
      }
    }
    return units << unit_shift_;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    const auto place = folder != nullptr ? folder->where : root_;
    const auto size =
        version_ != 0 ? static_cast<std::size_t>(folder != nullptr ? folder->size : root_size_) : folder_size_;
    const auto d = object(place, std::min<std::size_t>(size, 4u << 20)).bytes;
    return version_ != 0 ? long_entries(d) : entries(d);
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override { return object(file.where, file.size); }

  [[nodiscard]] bool can_change() const override { return zones_ == 0; }
  [[nodiscard]] bool has_folders() const override { return zones_ == 0; }

  std::string add(EditSource& disk, const FileEntry* folder, const NewFile& file) const override {
    const auto place = folder != nullptr ? folder->where : root_;
    auto d = changeable_folder(place);
    const auto name = new_name(d, kNone, file.name);
    const auto start = put_down(disk, file.bytes);
    const auto [load, run] = addresses(file);
    enter(d, new_entry(d, name, load, run, static_cast<std::uint32_t>(file.bytes.size()), start, false));
    write_folder(disk, place, d);
    return name;
  }

  std::string make_folder(EditSource& disk, const FileEntry* folder, std::string_view name) const override {
    const auto place = folder != nullptr ? folder->where : root_;
    auto d = changeable_folder(place);
    const auto shown = new_name(d, kNone, name);
    std::vector<std::uint8_t> made(folder_size_);
    const auto start = put_down(disk, made);                         // its place first; what is in it below
    std::ranges::copy(std::span(d).subspan(1, 4), made.begin() + 1); // "Hugo" or "Nick", as the folder above says
    std::ranges::copy(std::span(d).subspan(1, 4), made.end() - 5);
    const Ending ending = ending_of(folder_size_);
    write_letters(made, ending.name, 10, shown);
    write_letters(made, ending.title, 19, shown);
    put24(made, ending.parent, static_cast<std::uint32_t>(place));
    write_folder(disk, start, made);
    enter(d, new_entry(d, shown, 0, 0, static_cast<std::uint32_t>(folder_size_), start, true));
    write_folder(disk, place, d);
    return shown;
  }

  void remove(EditSource& disk, const FileEntry* folder, const FileEntry& file) const override {
    const auto place = folder != nullptr ? folder->where : root_;
    auto d = changeable_folder(place);
    const auto slot = slot_of(d, file);
    if (file.folder && !list(&file).empty()) {
      throw std::runtime_error("the folder isn't empty");
    }
    const auto at = d.begin() + static_cast<std::ptrdiff_t>(entry_at(slot));
    const auto end = d.begin() + static_cast<std::ptrdiff_t>(entry_at(most_entries()));
    std::ranges::fill(std::ranges::copy(at + kEntry, end, at).out, end, std::uint8_t{0});
    count_up(d);
    write_folder(disk, place, d);
    auto gaps = free_gaps();
    if (const auto length = sectors_of(file.folder ? folder_size_ : file.size); length != 0) {
      gaps.push_back({file.where, length});
    }
    write_free_map(disk, std::move(gaps));
  }

  std::string rename(EditSource& disk, const FileEntry* folder, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto place = folder != nullptr ? folder->where : root_;
    auto d = changeable_folder(place);
    const auto slot = slot_of(d, file);
    const auto name = new_name(d, slot, wanted);
    auto entry = std::span(d).subspan(entry_at(slot), kEntry);
    write_name(entry, name);
    sort(d);
    count_up(d);
    write_folder(disk, place, d);
    if (file.folder) { // its own name is at its end as well
      auto own = changeable_folder(file.where);
      write_letters(own, ending_of(folder_size_).name, 10, name);
      write_folder(disk, file.where, own);
    }
    return name;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    if (zones_ != 0) {
      const auto copy = source_->bytes(map_at_ + map_.size(), map_.size());
      if (copy != map_) {
        faults.add({}, "the two copies of its map aren't the same");
      }
      return; // a file that isn't in the map as it should be shows when it is read
    }
    const auto map = source_->bytes(0, 512);
    const std::uint64_t sectors = le24(map, 0xFC);
    constexpr std::uint64_t kLargestFloppy = 3200;
    BlockUse use(std::min<std::uint64_t>(sectors, source_->size() / 256 + 1), "sector");
    use.reserve(0, root_ + folder_size_ / 256);
    check_folder(faults, use, root_, "", 0);
    use.note_shared(faults, false);
    if (faults.mended()) {
      return;
    }
    std::vector<bool> free(static_cast<std::size_t>(sectors));
    for (std::size_t n = 0; n < std::min<std::size_t>(map[0x1FE], 0xF6); n += 3) {
      const std::uint64_t start = le24(map, n), length = le24(map, 0x100 + n);
      for (auto s = start; s < start + length && s < sectors; ++s) {
        free[static_cast<std::size_t>(s)] = true;
      }
    }
    const bool damaged =
        sum_of(std::span(map).first(256)) != map[0xFF] || sum_of(std::span(map).subspan(256)) != map[0x1FF];
    bool write = false;
    if (damaged) {
      write = faults.add({}, "its map of free space is damaged",
                         sectors <= kLargestFloppy ? "it is made anew from the files" : "");
    } else {
      write = use.compare_map(faults, 0, sectors, [&](std::uint64_t s) {
        // a hard disk has more on it than its files
        return free[static_cast<std::size_t>(s)] || (sectors > kLargestFloppy && !use.taken(s));
      });
    }
    if (write) {
      write_map(faults.disk(), map, use, sectors > kLargestFloppy ? &free : nullptr);
    }
  }

private:
  // ---- changing a disk with the old map ----

  static constexpr std::size_t kNone = ~std::size_t{0};

  // Where a folder's end has its own name, the folder above and its title (the User Guide's and the PRM's tables).
  struct Ending {
    std::size_t name, parent, title;
  };
  static constexpr Ending ending_of(std::size_t size) {
    return size == kOldFolder ? Ending{0x4CC, 0x4D6, 0x4D9} : Ending{0x7F0, 0x7DA, 0x7DD};
  }

  struct Gap {
    std::uint64_t start, length; // in sectors of 256 bytes
    auto operator<=>(const Gap&) const = default;
  };

  [[nodiscard]] std::size_t most_entries() const { return folder_size_ == kOldFolder ? 47 : 77; }
  static constexpr std::size_t entry_at(std::size_t slot) { return 5 + slot * kEntry; }

  // How many sectors of the map a file takes: a D disk's own sectors are four of them.
  [[nodiscard]] std::uint64_t sectors_of(std::uint64_t bytes) const {
    const std::uint64_t unit = folder_size_ == kNewFolder ? 4 : 1;
    return (bytes + unit * 256 - 1) / (unit * 256) * unit;
  }

  [[nodiscard]] std::vector<std::uint8_t> changeable_folder(std::uint64_t place) const {
    if (zones_ != 0) {
      throw std::runtime_error("disks with ADFS's new map can't be changed yet");
    }
    auto d = object(place, folder_size_).bytes;
    if (!is_folder(d, folder_size_)) {
      throw std::runtime_error("the folder is damaged");
    }
    return d;
  }

  [[nodiscard]] std::size_t count_of(std::span<const std::uint8_t> d) const {
    std::size_t n = 0;
    while (n < most_entries() && d[entry_at(n)] != 0) {
      ++n;
    }
    return n;
  }

  [[nodiscard]] std::string name_in(std::span<const std::uint8_t> entry) const {
    return trimmed(letters(entry.first(10), folder_size_ == kOldFolder ? 0x7F : 0xFF));
  }

  [[nodiscard]] std::size_t slot_of(std::span<const std::uint8_t> d, const FileEntry& file) const {
    for (std::size_t n = 0; n < count_of(d); ++n) {
      const auto e = d.subspan(entry_at(n), kEntry);
      if (name_in(e) == file.name && le24(e, 22) == file.where) {
        return n;
      }
    }
    throw std::runtime_error("\"" + file.name + "\" isn't on it");
  }

  // The name as it goes on the disk; `own` is the entry that may have it already.
  [[nodiscard]] std::string new_name(std::span<const std::uint8_t> d, std::size_t own, std::string_view wanted) const {
    const auto name = plain_letters(wanted, "$&@%^.:#*\"\\ ").substr(0, 10);
    if (name.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    const auto count = count_of(d);
    if (own == kNone && count == most_entries()) {
      throw std::runtime_error("the folder is full");
    }
    for (std::size_t n = 0; n < count; ++n) {
      if (n != own && upper(name_in(d.subspan(entry_at(n), kEntry))) == upper(name)) {
        throw std::runtime_error("there is a file called \"" + name + "\" on it already");
      }
    }
    return name;
  }

  static void put24(std::span<std::uint8_t> d, std::size_t at, std::uint32_t value) {
    for (std::size_t i = 0; i < 3; ++i) {
      d[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
  }
  static void put32(std::span<std::uint8_t> d, std::size_t at, std::uint32_t value) {
    put24(d, at, value);
    d[at + 3] = static_cast<std::uint8_t>(value >> 24);
  }

  // Letters that a carriage return ends, if there is room for one.
  static void write_letters(std::span<std::uint8_t> d, std::size_t at, std::size_t room, std::string_view text) {
    std::ranges::fill(d.subspan(at, room), std::uint8_t{0x0D});
    for (std::size_t i = 0; i < std::min(room, text.size()); ++i) {
      d[at + i] = static_cast<std::uint8_t>(text[i]);
    }
  }

  // An entry's name; its attributes stay, which in the small folders are the top bits of its letters.
  void write_name(std::span<std::uint8_t> entry, std::string_view name) const {
    std::array<std::uint8_t, 10> top{};
    for (std::size_t i = 0; i < top.size() && folder_size_ == kOldFolder; ++i) {
      top[i] = entry[i] & 0x80;
    }
    write_letters(entry, 0, top.size(), name);
    for (std::size_t i = 0; i < top.size(); ++i) {
      entry[i] |= top[i];
    }
  }

  [[nodiscard]] std::vector<std::uint8_t> new_entry(std::span<const std::uint8_t> d, std::string_view name,
                                                    std::uint32_t load, std::uint32_t run, std::uint32_t size,
                                                    std::uint64_t place, bool folder) const {
    std::vector<std::uint8_t> e(kEntry);
    if (folder_size_ == kOldFolder) {
      // to be read and written; a folder is locked, as *CDIR makes one
      const unsigned flags = folder ? 0b1101 : 0b0011;
      for (std::size_t n = 0; n < 4; ++n) {
        e[n] = static_cast<std::uint8_t>((flags >> n & 1) << 7);
      }
      e[25] = d[0]; // the folder's number when it was made
    } else {
      e[25] = folder ? 0b1000 : 0b0011;
    }
    write_name(e, name);
    put32(e, 10, load);
    put32(e, 14, run);
    put32(e, 18, size);
    put24(e, 22, static_cast<std::uint32_t>(place));
    return e;
  }

  // A file's two addresses, or in their place RISC OS's type and date, the time since 1900 in hundredths of a second.
  [[nodiscard]] std::pair<std::uint32_t, std::uint32_t> addresses(const NewFile& file) const {
    unsigned load = 0, run = 0;
    if (std::sscanf(file.kind.c_str(), "load &%X, run &%X", &load, &run) == 2) {
      return {load, run};
    }
    auto type = type_number(file.kind);
    if (!type) {
      if (folder_size_ == kOldFolder) { // an 8-bit machine's
        return {0, 0};
      }
      type = 0xFFD;
    }
    using namespace std::chrono;
    int y = 1900, mo = 1, d = 1, h = 0, mi = 0, s = 0;
    (void)std::sscanf(file.date.c_str(), "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s);
    const year_month_day date{year(y), month(static_cast<unsigned>(mo)), day(static_cast<unsigned>(d))};
    std::uint64_t hundredths = 0;
    if (date.ok() && y >= 1900) {
      const seconds since = sys_days(date) - sys_days(year(1900) / 1 / 1) + hours(h) + minutes(mi) + seconds(s);
      hundredths = static_cast<std::uint64_t>(since.count()) * 100;
    }
    return {0xFFF00000u | *type << 8 | static_cast<std::uint32_t>(hundredths >> 32 & 0xFF),
            static_cast<std::uint32_t>(hundredths)};
  }

  // The number before "Hugo" at both ends, in decimal: it is one more after each change.
  static void count_up(std::span<std::uint8_t> d) {
    unsigned number = d[0] + 1u;
    if ((number & 0x0F) > 9) {
      number += 6;
    }
    if (number > 0x99) {
      number = 0;
    }
    d[0] = d[d.size() - 6] = static_cast<std::uint8_t>(number);
  }

  void enter(std::vector<std::uint8_t>& d, std::span<const std::uint8_t> entry) const {
    std::ranges::copy(entry, d.begin() + static_cast<std::ptrdiff_t>(entry_at(count_of(d))));
    sort(d);
    count_up(d);
  }

  // The entries are in the order of their names, whether in capitals or not.
  void sort(std::span<std::uint8_t> d) const {
    std::vector<std::vector<std::uint8_t>> all;
    for (std::size_t n = 0; n < count_of(d); ++n) {
      const auto e = d.subspan(entry_at(n), kEntry);
      all.emplace_back(e.begin(), e.end());
    }
    std::ranges::stable_sort(all, {}, [this](const auto& e) { return upper(name_in(e)); });
    for (std::size_t n = 0; n < all.size(); ++n) {
      std::ranges::copy(all[n], d.subspan(entry_at(n)).begin());
    }
  }

  // A large folder's check byte: over what is before its entries' end, and over its last forty bytes (PRM 2, "Directory
  // check byte").
  [[nodiscard]] std::uint8_t folder_check(std::span<const std::uint8_t> d) const {
    std::uint32_t sum = 0;
    const auto add = [&sum](std::uint32_t value) { sum = std::rotr(sum, 13) ^ value; };
    const auto end = entry_at(count_of(d));
    std::size_t at = 0;
    for (; at + 4 <= end; at += 4) {
      add(le32(d, at));
    }
    for (; at < end; ++at) {
      add(d[at]);
    }
    for (at = kNewFolder - 40; at < kNewFolder - 4; at += 4) {
      add(le32(d, at));
    }
    return static_cast<std::uint8_t>(sum ^ sum >> 8 ^ sum >> 16 ^ sum >> 24);
  }

  void write_folder(EditSource& disk, std::uint64_t place, std::span<std::uint8_t> d) const {
    if (folder_size_ == kNewFolder) {
      d[kNewFolder - 1] = folder_check(d);
    }
    write_at(disk, place, d);
  }

  // Writes from this sector on; an L disk's sides may be by turns in the image, a track of each.
  void write_at(EditSource& disk, std::uint64_t sector, std::span<const std::uint8_t> bytes) const {
    constexpr std::uint64_t kTrack = 16 * 256;
    for (auto at = sector * 256; !bytes.empty();) {
      const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(kTrack - at % kTrack, bytes.size()));
      disk.write(*source_, on_image(at), bytes.first(count));
      bytes = bytes.subspan(count);
      at += count;
    }
  }

  // Puts these bytes where they go in one piece, as the old map has it, and gives back the first sector.
  std::uint64_t put_down(EditSource& disk, std::vector<std::uint8_t> bytes) const {
    const auto need = sectors_of(bytes.size());
    if (need == 0) {
      return 0;
    }
    auto gaps = free_gaps();
    const auto gap = std::ranges::find_if(gaps, [need](const Gap& g) { return g.length >= need; });
    if (gap == gaps.end()) {
      throw std::runtime_error(free_bytes().value_or(0) >= need * 256
                                   ? "no piece of the free space is large enough for it"
                                   : "there isn't enough room on the disk");
    }
    const auto start = gap->start;
    gap->start += need;
    gap->length -= need;
    write_free_map(disk, std::move(gaps));
    bytes.resize(static_cast<std::size_t>(need * 256));
    write_at(disk, start, bytes);
    return start;
  }

  static constexpr std::size_t kMapList = 0xF6; // 82 pieces, three bytes each

  [[nodiscard]] std::vector<Gap> free_gaps() const {
    const auto map = source_->bytes(0, 512);
    if (sum_of(std::span(map).first(256)) != map[0xFF] || sum_of(std::span(map).subspan(256)) != map[0x1FF]) {
      throw std::runtime_error("the disk's map of free space is damaged; check the disk first");
    }
    std::vector<Gap> gaps;
    for (std::size_t n = 0; n < std::min<std::size_t>(map[0x1FE], kMapList); n += 3) {
      gaps.push_back({le24(map, n), le24(map, 0x100 + n)});
    }
    return gaps;
  }

  void write_free_map(EditSource& disk, std::vector<Gap> gaps) const {
    std::ranges::sort(gaps);
    std::vector<Gap> joined;
    for (const auto& gap : gaps) {
      if (gap.length == 0) {
        continue;
      }
      if (!joined.empty() && joined.back().start + joined.back().length == gap.start) {
        joined.back().length += gap.length;
      } else {
        joined.push_back(gap);
      }
    }
    if (joined.size() * 3 > kMapList) {
      throw std::runtime_error("the free space is in too many pieces for the disk's map");
    }
    write_gaps(disk, source_->bytes(0, 512), joined);
  }

  void write_gaps(EditSource& disk, std::vector<std::uint8_t> map, std::span<const Gap> gaps) const {
    std::fill_n(map.begin(), kMapList, std::uint8_t{0});
    std::fill_n(map.begin() + 0x100, kMapList, std::uint8_t{0});
    std::size_t n = 0;
    for (const auto& gap : gaps) {
      put24(map, n, static_cast<std::uint32_t>(gap.start));
      put24(map, 0x100 + n, static_cast<std::uint32_t>(gap.length));
      n += 3;
    }
    map[0x1FE] = static_cast<std::uint8_t>(n);
    map[0xFF] = sum_of(std::span(map).first(256));
    map[0x1FF] = sum_of(std::span(map).subspan(256));
    disk.write(*source_, 0, map); // both sides' images begin with the first side
  }

  // The old map, from what no file has, and `only` of that what was free before.
  void write_map(EditSource& disk, std::vector<std::uint8_t> map, const BlockUse& use,
                 const std::vector<bool>* only) const {
    const std::uint64_t sectors = le24(map, 0xFC);
    const auto is_free = [&](std::uint64_t s) {
      return !use.taken(s) && (only == nullptr || (*only)[static_cast<std::size_t>(s)]);
    };
    std::vector<Gap> gaps;
    for (std::uint64_t s = 0; s < sectors && gaps.size() * 3 < kMapList; ++s) {
      const auto start = s;
      while (s < sectors && is_free(s)) {
        ++s;
      }
      if (s > start) {
        gaps.push_back({start, s - start});
      }
    }
    write_gaps(disk, std::move(map), gaps);
  }

  void check_folder(Faults& faults, BlockUse& use, std::uint64_t place, const std::string& above, int depth) const {
    const auto d = object(place, folder_size_).bytes;
    if (!is_folder(d, folder_size_)) {
      const auto path = above.empty() ? above : above.substr(0, above.size() - 1);
      auto mended = d;
      if (d.size() == folder_size_) {
        mended[folder_size_ - 6] = d[0];
      }
      const bool half_written = d.size() == folder_size_ && is_folder(mended, folder_size_);
      if (faults.add(path,
                     half_written ? "the machine stopped while it was writing this folder"
                                  : "it isn't a folder any more",
                     half_written ? "it is taken as it is" : "")) {
        faults.disk().write(*source_, on_image(place * 256 + folder_size_ - 6), std::span(d).first(1));
      }
      return;
    }
    for (const auto& f : entries(d)) {
      const auto path = above + f.name;
      const std::uint64_t unit = folder_size_ == kNewFolder ? 4 : 1; // a D disk's sectors are 1024 bytes
      const auto bytes = f.folder ? folder_size_ : f.size;
      const auto length = (bytes + unit * 256 - 1) / (unit * 256) * unit;
      bool fresh = true;
      for (std::uint64_t n = 0; n < length; ++n) {
        fresh = use.claim(f.where + n, path) && fresh;
      }
      if (f.folder && fresh && depth < 32) {
        check_folder(faults, use, f.where, path + "/", depth + 1);
      }
    }
  }

  // Where a byte of the disk is in the image, whose sides may be by turns.
  [[nodiscard]] std::uint64_t on_image(std::uint64_t at) const {
    constexpr std::uint64_t kTrack = 16 * 256, kTracks = 80;
    if (!sides_apart_) {
      return at;
    }
    const auto track = at / kTrack;
    return (track < kTracks ? track * 2 : (track - kTracks) * 2 + 1) * kTrack + at % kTrack;
  }

  static std::uint32_t le24(std::span<const std::uint8_t> d, std::size_t at) {
    return le16(d, at) | static_cast<std::uint32_t>(at + 2 < d.size() ? d[at + 2] : 0) << 16;
  }
  static std::uint8_t sum_of(std::span<const std::uint8_t> sector) { // of an old map's first 255 bytes, from the last
    unsigned sum = 255;
    for (std::size_t i = 255; i-- > 0;) {
      sum = (sum & 0xFF) + (sum >> 8) + sector[i];
    }
    return static_cast<std::uint8_t>(sum);
  }
  // A folder says "Hugo" (or "Nick") at both ends, with the same number before each.
  [[nodiscard]] static bool is_folder(std::span<const std::uint8_t> d, std::size_t size) {
    if (d.size() < size) {
      return false;
    }
    const auto mark = [&](std::size_t at) {
      const std::string_view text(reinterpret_cast<const char*>(d.data()) + at, 4);
      return text == "Hugo" || text == "Nick";
    };
    return mark(1) && mark(size - 5) && d[0] == d[size - 6];
  }

  // ---- the old map ----

  bool open_old_map() {
    const auto map = source_->bytes(0, 512);
    const auto sectors = le24(map, 0xFC);
    if (sectors == 0 || map[0x1FE] % 3 != 0 || map[0x1FE] > 0xF6) {
      return false;
    }
    if (is_folder(source_->bytes(0x200, kOldFolder), kOldFolder)) {
      root_ = 2;
      folder_size_ = kOldFolder;
    } else if (is_folder(source_->bytes(0x400, kNewFolder), kNewFolder)) {
      root_ = 4;
      folder_size_ = kNewFolder;
    } else {
      return false;
    }
    if (sum_of(std::span(map).first(256)) != map[0xFF] && sum_of(std::span(map).subspan(256)) != map[0x1FF] &&
        sectors * 256ull > source_->size() * 2) {
      return false;
    }
    std::string label;
    for (std::size_t i = 0; i < 10; ++i) { // its letters are by turns in the two sectors
      const auto c = map[(i % 2 == 0 ? 0xF7 : 0x1F6) + i / 2];
      if ((c & 0x7F) < 0x20) {
        break;
      }
      label += static_cast<char>(c & 0x7F);
    }
    label_ = trimmed(label);
    // An L disk has one side after the other; its image has them by turns, a track of each.
    constexpr std::uint32_t kLarge = 2560;
    if (folder_size_ == kOldFolder && sectors == kLarge && source_->size() > std::uint64_t{kLarge} * 128) {
      sides_apart_ = true;
      // an image may have them one after the other too: a folder far enough in shows which
      if (const auto first = first_folder(); first && !is_folder(object(*first, kOldFolder).bytes, kOldFolder)) {
        sides_apart_ = false;
      }
    }
    return true;
  }
  [[nodiscard]] std::optional<std::uint64_t> first_folder() const {
    for (const auto& f : list(nullptr)) {
      if (f.folder) {
        return f.where;
      }
    }
    return std::nullopt;
  }

  // ---- the new map ----

  bool open_new_map() {
    // the disk's record: in the boot block of one with several zones, or at the start of its only zone
    for (const std::uint64_t at : {std::uint64_t{0xDC0}, std::uint64_t{4}}) {
      const auto r = source_->bytes(at, 60);
      const auto sector_shift = r[0], id_length = r[4], unit_shift = r[5];
      const auto zones = static_cast<std::uint64_t>(r[9]) | (r[44] != 0 ? std::uint64_t{r[42]} << 8 : 0);
      const auto spare = le16(r, 10);
      const auto size = static_cast<std::uint64_t>(le32(r, 16)) | static_cast<std::uint64_t>(le32(r, 36)) << 32;
      if (sector_shift < 8 || sector_shift > 12 || id_length < sector_shift + 3 || id_length > 21 || unit_shift < 6 ||
          unit_shift > 24 || zones == 0 || spare < 32 || spare >= (8u << sector_shift) || size == 0 ||
          size > std::max<std::uint64_t>(source_->size() * 4, 1u << 21)) {
        continue;
      }
      sector_shift_ = sector_shift;
      id_length_ = id_length;
      unit_shift_ = unit_shift;
      zones_ = zones;
      zone_bits_ = (std::uint64_t{8} << sector_shift) - spare;
      share_shift_ = r[40] & 15;
      disk_size_ = size;
      version_ = le32(r, 44);
      root_ = le32(r, 12);
      root_size_ = version_ != 0 ? le32(r, 48) : kNewFolder;
      const auto middle = zones / 2;
      const auto start = (middle * zone_bits_ - (middle != 0 ? kRecordBits : 0)) << unit_shift;
      map_at_ = start;
      map_ = source_->bytes(start, static_cast<std::size_t>(zones << sector_shift));
      folder_size_ = kNewFolder;
      const auto root = object(root_, static_cast<std::size_t>(std::min<std::uint64_t>(root_size_, 4u << 20))).bytes;
      if (version_ != 0 ? is_long_folder(root) : is_folder(root, kNewFolder)) {
        label_ = trimmed(letters(std::span(r).subspan(22, 10), 0xFF));
        return true;
      }
    }
    zones_ = 0;
    version_ = 0;
    return false;
  }

  [[nodiscard]] std::uint64_t bits(std::uint64_t zone, std::uint64_t at, unsigned count) const {
    std::uint64_t value = 0;
    const auto base = (zone << sector_shift_) * 8 + at;
    for (unsigned i = 0; i < count; ++i) {
      const auto byte = static_cast<std::size_t>((base + i) / 8);
      value |= static_cast<std::uint64_t>(byte < map_.size() ? map_[byte] >> ((base + i) % 8) & 1 : 0) << i;
    }
    return value;
  }
  [[nodiscard]] std::uint64_t first_bit(std::uint64_t zone) const { return 32 + (zone == 0 ? kRecordBits : 0); }
  [[nodiscard]] std::uint64_t end_bit(std::uint64_t zone) const {
    const auto units = disk_size_ >> unit_shift_;
    const auto before = zone == 0 ? 0 : zone * zone_bits_ - kRecordBits;
    const auto own = zone_bits_ - (zone == 0 ? kRecordBits : 0);
    return first_bit(zone) + std::min(own, units > before ? units - before : 0);
  }
  // How many units the piece that starts at this bit has: to the first one after its number.
  [[nodiscard]] std::uint64_t length_at(std::uint64_t zone, std::uint64_t at) const {
    const auto end = end_bit(zone);
    auto to = at + id_length_;
    while (to < end && bits(zone, to, 1) == 0) {
      ++to;
    }
    return std::min(to + 1, end) - at;
  }

  struct Piece {
    std::uint64_t start, length; // in bytes
  };
  // The pieces of a fragment, in order: from the zone its number belongs to on, and round.
  [[nodiscard]] std::vector<Piece> pieces(std::uint64_t id) const {
    std::vector<Piece> out;
    const auto first = id == 2 ? zones_ / 2 : (id / (zone_bits_ / (id_length_ + 1))) % zones_;
    for (std::uint64_t n = 0; n < zones_; ++n) {
      const auto zone = (first + n) % zones_;
      const auto before = zone == 0 ? 0 : zone * zone_bits_ - kRecordBits;
      std::uint64_t free = bits(zone, 8, 15) != 0 ? 8 + bits(zone, 8, 15) : 0; // the next free piece's place
      for (auto at = first_bit(zone); at + id_length_ < end_bit(zone);) {
        const auto length = length_at(zone, at);
        const auto number = bits(zone, at, id_length_);
        if (at == free) {
          free = number != 0 ? at + number : 0;
        } else if (number == id) {
          out.push_back({(before + at - first_bit(zone)) << unit_shift_, length << unit_shift_});
        }
        at += length;
      }
    }
    return out;
  }

  // ---- files and folders ----

  [[nodiscard]] FileData object(std::uint64_t place, std::uint64_t size) const {
    if (zones_ == 0) {
      if (!sides_apart_) {
        return read_run(*source_, place * 256, size);
      }
      FileData out;
      constexpr std::uint64_t kTrack = 16 * 256, kTracks = 80;
      for (std::uint64_t at = place * 256, left = size; left != 0;) {
        const auto track = at / kTrack, within = at % kTrack;
        if (track >= 2 * kTracks) {
          out.problem = "it goes on past the end of the disk";
          break;
        }
        const auto count = std::min(left, kTrack - within);
        const auto there = (track < kTracks ? track * 2 : (track - kTracks) * 2 + 1) * kTrack + within;
        append(out, read_run(*source_, there, count));
        at += count;
        left -= count;
      }
      return out;
    }
    FileData out;
    if (size == 0) {
      return out;
    }
    std::uint64_t skip = (place & 0xFF) != 0 ? ((place & 0xFF) - 1) << (sector_shift_ + share_shift_) : 0;
    std::uint64_t left = size;
    for (const auto& piece : pieces(place >> 8)) {
      if (skip >= piece.length) {
        skip -= piece.length;
        continue;
      }
      const auto count = std::min(left, piece.length - skip);
      append(out, read_run(*source_, piece.start + skip, count));
      skip = 0;
      left -= count;
      if (left == 0) {
        break;
      }
    }
    if (left != 0) {
      out.problem = "the disk's map doesn't have all of it";
    }
    return out;
  }
  static void append(FileData& to, FileData part) {
    for (auto r : part.bad) {
      r.offset += to.bytes.size();
      to.bad.push_back(r);
    }
    to.bytes.insert(to.bytes.end(), part.bytes.begin(), part.bytes.end());
    if (to.problem.empty()) {
      to.problem = std::move(part.problem);
    }
  }

  [[nodiscard]] std::vector<FileEntry> entries(std::span<const std::uint8_t> d) const {
    std::vector<FileEntry> out;
    if (!is_folder(d, folder_size_)) {
      return out;
    }
    const std::size_t most = folder_size_ == kOldFolder ? 47 : 77;
    for (std::size_t i = 0; i < most; ++i) {
      const auto e = d.subspan(5 + i * kEntry, kEntry);
      if (e[0] == 0) {
        break;
      }
      FileEntry f;
      unsigned flags = e[25];
      if (folder_size_ == kOldFolder) { // they are the top bits of the name's letters
        flags = 0;
        for (std::size_t n = 0; n < 4; ++n) {
          flags |= static_cast<unsigned>(e[n] >> 7) << n;
        }
      }
      f.name = trimmed(letters(e.first(10), folder_size_ == kOldFolder ? 0x7F : 0xFF));
      fill(f, le32(e, 10), le32(e, 14), le32(e, 18), le24(e, 22), flags);
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] static bool is_long_folder(std::span<const std::uint8_t> d) {
    return d.size() >= 64 && std::string_view(reinterpret_cast<const char*>(d.data()) + 4, 4) == "SBPr" &&
           std::string_view(reinterpret_cast<const char*>(d.data()) + d.size() - 8, 4) == "oven";
  }
  [[nodiscard]] std::vector<FileEntry> long_entries(std::span<const std::uint8_t> d) const {
    std::vector<FileEntry> out;
    if (!is_long_folder(d)) {
      return out;
    }
    constexpr std::size_t kHeader = 28, kLongEntry = 28;
    const std::size_t count = le32(d, 16);
    const auto start = kHeader + ((le32(d, 8) + 4) & ~std::size_t{3}); // after the folder's own name
    if (count > d.size() / kLongEntry) {
      return out;
    }
    const auto names = start + count * kLongEntry;
    for (std::size_t i = 0; i < count && names <= d.size(); ++i) {
      const auto e = d.subspan(start + i * kLongEntry, kLongEntry);
      const std::size_t length = le32(e, 20), at = le32(e, 24);
      if (length > d.size() || at > d.size() || names + at + length > d.size()) {
        break;
      }
      FileEntry f;
      f.name = letters(d.subspan(names + at, length), 0xFF);
      fill(f, le32(e, 0), le32(e, 4), le32(e, 8), le32(e, 12), le32(e, 16));
      out.push_back(std::move(f));
    }
    return out;
  }

  static void fill(FileEntry& f, std::uint32_t load, std::uint32_t run, std::uint32_t size, std::uint32_t place,
                   unsigned flags) {
    f.folder = (flags & 8) != 0;
    f.size = size;
    f.where = place;
    f.attributes = (flags & 4) != 0 ? "locked" : "";
    // A type and a date in the place of the addresses; but an 8-bit machine's own are &FFFFxxxx, both of them.
    if (load >> 20 == 0xFFF && (load >> 16 != 0xFFFF || run >> 16 != 0xFFFF)) {
      if (!f.folder) {
        f.kind = type_name(load >> 8 & 0xFFF);
      }
      using namespace std::chrono;
      const auto hundredths = static_cast<std::int64_t>(static_cast<std::uint64_t>(load & 0xFF) << 32 | run);
      const auto when = sys_days(year(1900) / 1 / 1) + seconds(hundredths / 100);
      f.date = std::format("{:%Y-%m-%d %H:%M:%S}", when);
    } else if (!f.folder) {
      f.kind = std::format("load &{:X}, run &{:X}", load, run);
    }
  }

  static constexpr std::uint64_t kRecordBits = 60 * 8; // the disk's record, in the first zone

  std::shared_ptr<const Source> source_;
  std::string label_;
  std::uint64_t root_ = 0;
  std::uint64_t root_size_ = 0;
  std::size_t folder_size_ = 0;
  bool sides_apart_ = false;
  // the new map's
  std::vector<std::uint8_t> map_;
  std::uint64_t map_at_ = 0;
  std::uint64_t zones_ = 0; // 0: the old map
  std::uint64_t zone_bits_ = 0, disk_size_ = 0;
  unsigned sector_shift_ = 0, id_length_ = 0, unit_shift_ = 0, share_shift_ = 0;
  std::uint32_t version_ = 0; // 1: long names
};

} // namespace

std::unique_ptr<FilingSystem> open_adfs(std::shared_ptr<const Source> source) {
  auto files = std::make_unique<Adfs>(std::move(source));
  return files->open() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <set>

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

std::string type_name(unsigned type) {
  static constexpr std::array<std::pair<unsigned, std::string_view>, 20> kNames = {
      {{0xFFF, "Text"},     {0xFFE, "Command"}, {0xFFD, "Data"},       {0xFFC, "Utility"},
       {0xFFB, "BASIC"},    {0xFFA, "Module"},  {0xFF9, "Sprite"},     {0xFF8, "Program"},
       {0xFF7, "BBC font"}, {0xFF6, "Font"},    {0xFF5, "PostScript"}, {0xFED, "Palette"},
       {0xFEC, "Template"}, {0xFEB, "Obey"},    {0xFEA, "Desktop"},    {0xFCA, "Squash"},
       {0xDDC, "Archive"},  {0xAFF, "Draw"},    {0xAF1, "Music"},      {0xADF, "PostScript font"}}};
  const auto it = std::ranges::find(kNames, type, &std::pair<unsigned, std::string_view>::first);
  return it != kNames.end() ? std::string(it->second) : std::format("type {:03X}", type);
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
  // The old map, from what no file has, and `only` of that what was free before.
  void write_map(EditSource& disk, std::vector<std::uint8_t> map, const BlockUse& use,
                 const std::vector<bool>* only) const {
    const std::uint64_t sectors = le24(map, 0xFC);
    constexpr std::size_t kList = 0xF6; // 82 pieces, three bytes each
    std::fill_n(map.begin(), kList, std::uint8_t{0});
    std::fill_n(map.begin() + 0x100, kList, std::uint8_t{0});
    const auto is_free = [&](std::uint64_t s) {
      return !use.taken(s) && (only == nullptr || (*only)[static_cast<std::size_t>(s)]);
    };
    std::size_t n = 0;
    for (std::uint64_t s = 0; s < sectors && n < kList;) {
      auto end = s;
      while (end < sectors && is_free(end)) {
        ++end;
      }
      if (end > s) {
        for (std::size_t b = 0; b < 3; ++b) {
          map[n + b] = static_cast<std::uint8_t>(s >> (8 * b));
          map[0x100 + n + b] = static_cast<std::uint8_t>((end - s) >> (8 * b));
        }
        n += 3;
      }
      s = end + 1;
    }
    map[0x1FE] = static_cast<std::uint8_t>(n);
    map[0xFF] = sum_of(std::span(map).first(256));
    map[0x1FF] = sum_of(std::span(map).subspan(256));
    disk.write(*source_, 0, map); // both sides' images begin with the first side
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

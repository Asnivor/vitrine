// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <stdexcept>
#include <string_view>

// The FAT filing system, 12, 16 and 32 bits: MS-DOS, the MSX, the Atari ST, the PC-98 and the rest. From Microsoft's
// "FAT: General Overview of On-Disk Format" (1.03).

namespace vitrine::media {
namespace {

struct Layout {
  std::uint32_t sector = 512; // bytes
  std::uint32_t cluster = 0;  // bytes
  std::uint64_t fat = 0;      // where the first is
  std::uint64_t fat_bytes = 0;
  std::uint64_t root = 0; // FAT12/16: where the root folder is
  std::uint32_t root_entries = 0;
  std::uint32_t root_cluster = 0; // FAT32
  std::uint64_t data = 0;         // cluster 2
  std::uint32_t clusters = 0;
  int bits = 12;
  bool human = false; // Human68k's: a name goes on in the ten bytes DOS leaves spare
};

// The layout from a boot sector's parameters, if they make sense for a disk this size.
std::optional<Layout> from_boot_sector(const Source& source) {
  const auto b = source.bytes(0, 512);
  Layout l;
  l.sector = le16(b, 11);
  const std::uint32_t per_cluster = b[13], fats = b[16];
  // TOS takes a floppy's FAT to follow its boot sector whatever this says, and many ST disks say 0
  const std::uint32_t reserved = std::max<std::uint32_t>(le16(b, 14), 1);
  l.root_entries = le16(b, 17);
  std::uint64_t total = le16(b, 19), fat_sectors = le16(b, 22);
  if (total == 0) {
    total = le32(b, 32);
  }
  if (fat_sectors == 0) {
    fat_sectors = le32(b, 36);
    l.root_cluster = le32(b, 44);
  }
  const auto power = [](std::uint32_t x) { return x != 0 && (x & (x - 1)) == 0; };
  if (!power(l.sector) || l.sector < 128 || l.sector > 16384 || !power(per_cluster) || fats == 0 || fats > 4 ||
      fat_sectors == 0 || total == 0 || (l.root_entries == 0 && l.root_cluster < 2)) {
    return std::nullopt;
  }
  l.cluster = per_cluster * l.sector;
  l.fat = std::uint64_t{reserved} * l.sector;
  l.fat_bytes = fat_sectors * l.sector;
  l.root = l.fat + fats * l.fat_bytes;
  l.data = l.root + (l.root_entries * 32ull + l.sector - 1) / l.sector * l.sector;
  const std::uint64_t whole = total * l.sector;
  // an image may be cut short of its last, empty tracks, but not of its folders
  if (whole <= l.data || l.data >= source.size() || whole > source.size() * 4) {
    return std::nullopt;
  }
  const std::uint64_t clusters = (whole - l.data) / l.cluster;
  l.bits = l.root_entries == 0 ? 32 : clusters < 4085 ? 12 : 16;
  // An Atari ST's partition has 16 bits however small it is: it shows in the first two entries and the table's length.
  if (const auto start = source.bytes(l.fat, 4);
      l.bits == 12 && source.size() > 4'000'000 && start[1] == 0xFF && start[2] == 0xFF && start[3] == 0xFF &&
      (clusters + 2) * 2 <= l.fat_bytes && l.fat_bytes > (clusters + 2) * 3 / 2 + 2 * l.sector) {
    l.bits = 16;
  }
  if (clusters > 0x0FFFFFF0 || (clusters + 2) * static_cast<std::uint64_t>(l.bits) / 8 > l.fat_bytes + l.sector) {
    return std::nullopt;
  }
  l.clusters = static_cast<std::uint32_t>(clusters);
  return l;
}

// Disks from before the parameters (PC-DOS 1, many MSX and some ST disks) go by the FAT's first byte.
std::optional<Layout> from_media_byte(const Source& source) {
  struct Known {
    std::uint8_t media;
    std::uint64_t size;
    std::uint32_t per_cluster, fat_sectors, root_entries;
  };
  constexpr std::uint64_t kX68000 = 77 * 2 * 8 * 1024; // its boot sector has no parameters DOS would know
  if (const auto fat = source.bytes(1024, 3);
      source.size() == kX68000 && fat[0] >= 0xF8 && fat[1] == 0xFF && fat[2] == 0xFF) {
    Layout l;
    l.sector = l.cluster = 1024;
    l.fat = 1024;
    l.fat_bytes = 2 * 1024;
    l.root = l.fat + 2 * l.fat_bytes;
    l.root_entries = 192;
    l.data = l.root + l.root_entries * 32ull;
    l.clusters = static_cast<std::uint32_t>((kX68000 - l.data) / l.cluster);
    l.human = true;
    return l;
  }
  static constexpr std::array kKnown = {Known{0xFE, 163840, 1, 1, 64},   Known{0xFF, 327680, 2, 1, 112},
                                        Known{0xFC, 184320, 1, 2, 64},   Known{0xFD, 368640, 2, 2, 112},
                                        Known{0xF8, 368640, 2, 2, 112},  Known{0xF9, 737280, 2, 3, 112},
                                        Known{0xFA, 327680, 2, 1, 112},  Known{0xFB, 655360, 2, 2, 112},
                                        Known{0xF9, 1228800, 1, 7, 224}, Known{0xF0, 1474560, 1, 9, 224}};
  const auto fat = source.bytes(512, 3);
  for (const auto& k : kKnown) {
    if (fat[0] == k.media && fat[1] == 0xFF && fat[2] == 0xFF && source.size() == k.size) {
      Layout l;
      l.cluster = k.per_cluster * 512;
      l.fat = 512;
      l.fat_bytes = k.fat_sectors * 512ull;
      l.root = 512 + 2 * l.fat_bytes;
      l.root_entries = k.root_entries;
      l.data = l.root + k.root_entries * 32ull;
      l.clusters = static_cast<std::uint32_t>((k.size - l.data) / l.cluster);
      return l;
    }
  }
  return std::nullopt;
}

// A Human68k name: eight letters, ten more, and the extension. Its kana are given as they are; a character of two bytes
// by its number, "{834F}".
std::string human_name(std::span<const std::uint8_t> e) {
  std::vector<std::uint8_t> bytes(e.begin(), e.begin() + 8);
  if (e[12] != 0) {
    bytes.insert(bytes.end(), e.begin() + 12, e.begin() + 22);
    bytes.erase(std::ranges::find(bytes, 0), bytes.end());
  }
  const auto trim = [&] {
    while (!bytes.empty() && bytes.back() == ' ') {
      bytes.pop_back();
    }
  };
  trim();
  if (e[8] != ' ' || e[9] != ' ' || e[10] != ' ') {
    bytes.push_back('.');
    bytes.insert(bytes.end(), e.begin() + 8, e.begin() + 11);
    trim();
  }
  std::string s;
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    const auto c = bytes[i];
    if (c >= 0x20 && c < 0x7F) {
      s += static_cast<char>(c);
    } else if (c > 0xA0 && c < 0xE0) {
      const unsigned kana = 0xFF61 + (c - 0xA1u);
      s += {static_cast<char>(0xE0 | kana >> 12), static_cast<char>(0x80 | (kana >> 6 & 0x3F)),
            static_cast<char>(0x80 | (kana & 0x3F))};
    } else if (c >= 0x80 && i + 1 < bytes.size()) {
      s += std::format("{{{:02X}{:02X}}}", c, bytes[++i]);
    } else {
      s += std::format("{{{:02X}}}", c);
    }
  }
  return s;
}

std::string short_name(std::span<const std::uint8_t> e) {
  const auto part = [&](std::size_t from, std::size_t count, bool lower) {
    std::string s;
    for (std::size_t i = from; i < from + count; ++i) {
      std::uint8_t c = i == 0 && e[0] == 0x05 ? 0xE5 : e[i];
      if (c == 0) {
        break; // filled up with zeros
      }
      if (lower && c >= 'A' && c <= 'Z') {
        c = static_cast<std::uint8_t>(c + 32);
      }
      if (c >= 0x20 && c < 0x7F) {
        s += static_cast<char>(c);
      } else {
        s += std::format("{{{:02X}}}", c);
      }
    }
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  };
  auto name = part(0, 8, (e[12] & 0x08) != 0);
  if (const auto extension = part(8, 3, (e[12] & 0x10) != 0); !extension.empty()) {
    name += "." + extension;
  }
  return name;
}

std::string utf8(std::u16string_view text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    std::uint32_t c = text[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000) {
      c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00u);
    } else if (c >= 0xD800 && c < 0xE000) {
      c = 0xFFFD;
    }
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | c >> 6);
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xE0 | c >> 12);
      out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | c >> 18);
      out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
      out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

class Fat : public FilingSystem {
public:
  Fat(std::shared_ptr<const Source> source, const Layout& layout) : source_(std::move(source)), l_(layout) {}

  [[nodiscard]] std::string name() const override {
    return l_.human ? "FAT12 (Human68k)" : std::format("FAT{}", l_.bits);
  }

  // The FAT must begin as one and the root folder hold only entries DOS makes.
  [[nodiscard]] bool plausible() const {
    const auto fat = source_->bytes(l_.fat, 4);
    // the first byte is the media's, F0 or F8 to FF, and the rest of the two entries is ones; the ST's own formatter
    // leaves them 0, and FTL's games all but the first. TOS never looks: some games' disks have F7 or a cluster's
    // number
    const bool begins = (fat[0] >= 0xF8 || fat[0] == 0xF0) && fat[1] == 0xFF;
    const bool odd = fat[1] == 0xFF && fat[2] == 0xFF;
    const bool zero = (fat[0] == 0 || fat[0] == 0xFF) && fat[1] == 0 && fat[2] == 0;
    if (!begins && !zero && !odd) {
      return false;
    }
    int entries = 0, wrong = 0;
    const auto root = l_.bits == 32 ? chain(l_.root_cluster, l_.cluster).bytes
                                    : source_->bytes(l_.root, std::size_t{l_.root_entries} * 32);
    for (std::size_t i = 0; i + 32 <= root.size() && root[i] != 0; i += 32) {
      const auto e = std::span(root).subspan(i, 32);
      if (e[0] == 0xE5 || (e[11] & 0x3F) == 0x0F) {
        continue;
      }
      ++entries;
      // (a name may be filled up with zeros instead of spaces)
      const bool letters =
          std::ranges::all_of(e.first(11), [](std::uint8_t c) { return c >= 0x20 || c == 0x05 || c == 0; });
      const auto first = first_cluster(e);
      if (!letters || (e[11] & 0xC0) != 0 || first == 1 || first >= l_.clusters + 2) {
        ++wrong;
      }
    }
    return entries == 0 ? begins : wrong * 8 <= entries;
  }

  [[nodiscard]] std::string label() const override {
    std::string found;
    walk(nullptr, [&](std::span<const std::uint8_t> e, const std::string&) {
      if ((e[11] & 0x18) == 0x08 && found.empty()) {
        found.assign(e.begin(), e.begin() + 11);
        std::ranges::replace_if(found, [](char c) { return c < 0x20 || c > 0x7E; }, '?');
        found.erase(found.find_last_not_of(' ') + 1);
      }
    });
    return found;
  }

  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = 0;
    for (std::uint32_t c = 2; c < l_.clusters + 2; ++c) {
      free += next(c) == 0 ? l_.cluster : 0;
    }
    return free;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    std::vector<FileEntry> files;
    walk(folder, [&](std::span<const std::uint8_t> e, const std::string& long_name) {
      if ((e[11] & 0x08) != 0 || e[0] == '.') {
        return; // the disk's name; "." and ".."
      }
      FileEntry f;
      f.name = l_.human ? human_name(e) : long_name.empty() ? short_name(e) : long_name;
      f.folder = (e[11] & 0x10) != 0;
      f.size = f.folder ? 0 : le32(e, 28);
      f.where = first_cluster(e);
      static constexpr std::array<std::pair<int, std::string_view>, 4> kBits = {
          {{0x01, "read-only"}, {0x02, "hidden"}, {0x04, "system"}, {0x20, "archive"}}};
      for (const auto& [bit, text] : kBits) {
        if ((e[11] & bit) != 0) {
          f.attributes += (f.attributes.empty() ? "" : ", ") + std::string(text);
        }
      }
      if (const auto day = le16(e, 24); day != 0) {
        const auto time = le16(e, 22);
        f.date = std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", 1980 + (day >> 9), day >> 5 & 15, day & 31,
                             time >> 11, time >> 5 & 63, (time & 31) * 2);
      }
      files.push_back(std::move(f));
    });
    return files;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    if (file.size == 0) {
      return {};
    }
    auto data = chain(static_cast<std::uint32_t>(file.where), file.size);
    if (data.bytes.size() > file.size) {
      data.bytes.resize(static_cast<std::size_t>(file.size));
    } else if (data.bytes.size() < file.size && data.problem.empty()) {
      data.problem = std::format("only {} of its {} bytes are on the disk", data.bytes.size(), file.size);
    }
    std::erase_if(data.bad, [&](const Range& r) { return r.offset >= file.size; });
    return data;
  }

  [[nodiscard]] bool has_folders() const override { return true; }
  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* folder, const NewFile& file) const override {
    const auto name = new_name(folder, file.name);
    const auto clusters = allocate(disk, (file.bytes.size() + l_.cluster - 1) / l_.cluster);
    for (std::size_t i = 0; i < clusters.size(); ++i) {
      std::vector<std::uint8_t> x(l_.cluster);
      const auto from = i * l_.cluster;
      std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(from),
                  std::min<std::size_t>(l_.cluster, file.bytes.size() - from), x.begin());
      disk.write(*source_, place(clusters[i]), x);
    }
    put_entry(disk, folder, name, 0x20, clusters.empty() ? 0 : clusters[0],
              static_cast<std::uint32_t>(file.bytes.size()), file.date);
    return shown(name);
  }

  std::string make_folder(EditSource& disk, const FileEntry* folder, std::string_view wanted) const override {
    const auto name = new_name(folder, wanted);
    const auto cluster = allocate(disk, 1)[0];
    disk.write(*source_, place(cluster), std::vector<std::uint8_t>(l_.cluster));
    Name dot{};
    dot.fill(' ');
    dot[0] = '.';
    disk.write(*source_, place(cluster), entry(dot, 0x10, cluster, 0, {}));
    dot[1] = '.';
    const auto above = folder != nullptr ? static_cast<std::uint32_t>(folder->where) : 0;
    disk.write(*source_, place(cluster) + 32, entry(dot, 0x10, above, 0, {}));
    put_entry(disk, folder, name, 0x10, cluster, 0, {});
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* folder, const FileEntry& file) const override {
    const auto slot = find_entry(folder, file);
    for (auto at = slot.first_long; at <= slot.own; ++at) {
      disk.write(*source_, slot.places[at], std::array<std::uint8_t, 1>{0xE5});
    }
    std::set<std::uint32_t> seen;
    for (auto c = static_cast<std::uint32_t>(file.where); c >= 2 && c < l_.clusters + 2 && seen.insert(c).second;) {
      const auto after = next(c);
      set_next(disk, c, 0);
      c = after;
    }
    forget_free(disk);
  }

  std::string rename(EditSource& disk, const FileEntry* folder, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto slot = find_entry(folder, file);
    if (wanted == file.name) {
      return file.name;
    }
    const auto name = new_name(folder, wanted);
    for (auto at = slot.first_long; at < slot.own; ++at) { // the long name goes: it would be wrong
      disk.write(*source_, slot.places[at], std::array<std::uint8_t, 1>{0xE5});
    }
    disk.write(*source_, slot.places[slot.own], name);
    // not in small letters; nor with the rest of a Human68k name
    disk.write(*source_, slot.places[slot.own] + 12, std::vector<std::uint8_t>(l_.human ? 10 : 1));
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    if (choose_table(faults)) {
      return;
    }
    BlockUse use(l_.clusters + 2ull, "cluster");
    use.reserve(0, 2);
    check_tree(faults, use);
    use.note_shared(faults, true);
    if (faults.mended()) {
      return; // the table is out of date
    }
    // a cluster marked as bad is neither free nor lost
    for (std::uint32_t c = 2; c < l_.clusters + 2; ++c) {
      if (next(c) == bad_mark()) {
        use.reserve(c);
      }
    }
    if (use.compare_map(faults, 2, l_.clusters + 2ull,
                        [&](std::uint64_t c) { return next(static_cast<std::uint32_t>(c)) == 0; })) {
      for (std::uint32_t c = 2; c < l_.clusters + 2; ++c) {
        if (!use.taken(c) && next(c) != 0) {
          set_next(faults.disk(), c, 0);
        }
      }
      forget_free(faults.disk());
    }
  }

private:
  using Name = std::array<std::uint8_t, 11>;

  static constexpr std::uint32_t kEnd = 0x0FFFFFFF;

  [[nodiscard]] std::uint32_t bad_mark() const { return l_.bits == 12 ? 0xFF7 : l_.bits == 16 ? 0xFFF7 : 0x0FFFFFF7; }

  void check_tree(Faults& faults, BlockUse& use) const {
    if (l_.bits == 32) {
      (void)follow(l_.root_cluster, "", faults, use);
    }
    check_folder(nullptr, "", 0, faults, use);
  }

  // The table of clusters is there twice, and they should be the same. Where they aren't, the one the files agree with
  // is the right one. True if it was put right now.
  [[nodiscard]] bool choose_table(Faults& faults) const {
    const auto copies = (l_.root - l_.fat) / l_.fat_bytes;
    const auto size =
        std::min<std::uint64_t>(l_.fat_bytes, ((l_.clusters + 2ull) * static_cast<std::uint64_t>(l_.bits) + 7) / 8);
    const auto table = [&](std::uint64_t n) {
      return source_->bytes(l_.fat + n * l_.fat_bytes, static_cast<std::size_t>(size));
    };
    const auto first = table(0);
    std::uint64_t other = 0;
    for (std::uint64_t n = 1; n < copies && other == 0; ++n) {
      other = table(n) != first ? n : 0;
    }
    if (other == 0) {
      return false;
    }
    const auto wrong = [&](std::uint64_t n) {
      auto layout = l_;
      layout.fat += n * l_.fat_bytes;
      Faults found;
      BlockUse use(l_.clusters + 2ull, "cluster");
      use.reserve(0, 2);
      Fat(source_, layout).check_tree(found, use);
      use.note_shared(found, false);
      return found.found().size();
    };
    const auto right = wrong(other) < wrong(0) ? other : 0;
    if (faults.add({}, "the two copies of its table of clusters aren't the same",
                   right == 0 ? "the second is made like the first, which goes with the files"
                              : "the first is made like the second, which goes with the files better")) {
      const auto good = table(right);
      for (std::uint64_t n = 0; n < copies; ++n) {
        faults.disk().write(*source_, l_.fat + n * l_.fat_bytes, good);
      }
      return true;
    }
    return false;
  }

  // The clusters of a file, up to where its chain is no longer one; the chain is ended there.
  std::vector<std::uint32_t> follow(std::uint32_t first, const std::string& path, Faults& faults, BlockUse& use) const {
    std::vector<std::uint32_t> out;
    std::set<std::uint32_t> seen;
    for (auto c = first; seen.insert(c).second;) {
      out.push_back(c);
      (void)use.claim(c, path);
      const auto after = next(c);
      if (after == 0xFFFFFFFF) {
        return out;
      }
      if (after < 2 || after >= l_.clusters + 2) {
        if (faults.add(path,
                       after == 0 ? "its chain of clusters runs into one that is free"
                                  : "its chain of clusters leads off the disk",
                       "it ends there")) {
          set_next(faults.disk(), c, kEnd);
        }
        return out;
      }
      c = after;
    }
    if (faults.add(path, "its chain of clusters loops", "it ends before it would begin again")) {
      set_next(faults.disk(), out.back(), kEnd);
    }
    return out;
  }

  void check_folder(const FileEntry* folder, const std::string& above, int depth, Faults& faults, BlockUse& use) const {
    const auto names = list(folder); // those of the entries that count, in their order
    std::size_t n = 0;
    const auto own = folder != nullptr ? static_cast<std::uint32_t>(folder->where) : 0;
    for (const auto at : places(folder)) {
      const auto e = source_->bytes(at, 32);
      if (e[0] == 0) {
        break;
      }
      if (e[0] == 0xE5 || (e[11] & 0x08) != 0 || e[0] == '.') {
        continue;
      }
      if (n >= names.size()) {
        break;
      }
      const auto& entry = names[n++];
      const auto path = above + entry.name;
      const auto put = [&](std::size_t offset, std::span<const std::uint8_t> bytes) {
        faults.disk().write(*source_, at + offset, bytes);
      };
      const auto forget = [&] { put(0, std::array<std::uint8_t, 1>{0xE5}); };
      const auto empty = [&] { // no clusters, and no length
        put(20, std::array<std::uint8_t, 2>{});
        put(26, std::array<std::uint8_t, 6>{});
      };
      if (!std::all_of(e.begin(), e.begin() + 11, [](std::uint8_t c) { return c >= 0x20 || c == 0x05 || c == 0; }) ||
          (e[11] & 0xC0) != 0) {
        if (faults.add(path, "it isn't an entry any system would have written", "the entry is deleted")) {
          forget();
        }
        continue;
      }
      const auto first = first_cluster(e);
      if (first < 2 || first >= l_.clusters + 2) {
        if (first == 0 && !entry.folder && entry.size == 0) {
          continue; // an empty file
        }
        if (faults.add(path, first == 0 ? "it has no clusters" : "it starts outside the disk",
                       entry.folder ? "it is deleted, as nothing of it can be found"
                                    : "it is kept, as an empty file")) {
          entry.folder ? forget() : empty();
        }
        continue;
      }
      if (entry.folder && use.taken(first)) {
        if (faults.add(path, "it is another name for something already seen, not a folder of its own",
                       "the name is deleted")) {
          forget();
        }
        continue;
      }
      const auto clusters = follow(first, path, faults, use);
      if (entry.folder) {
        check_dots(path, first, own, faults);
        if (depth < 32) {
          check_folder(&entry, path + "/", depth + 1, faults, use);
        }
        continue;
      }
      const auto held = clusters.size() * std::uint64_t{l_.cluster};
      if (entry.size == 0) {
        if (faults.add(path, "it is empty, but has clusters", "they are given back")) {
          empty();
        }
      } else if (entry.size > held) {
        if (faults.add(path, std::format("only {} of its {} bytes are on the disk", held, entry.size),
                       "its length is put right")) {
          std::array<std::uint8_t, 4> size{};
          put16(size, 0, static_cast<std::uint32_t>(held & 0xFFFF));
          put16(size, 2, static_cast<std::uint32_t>(held >> 16));
          put(28, size);
        }
      } else if (held - entry.size >= l_.cluster) {
        const auto need = static_cast<std::size_t>((entry.size + l_.cluster - 1) / l_.cluster);
        if (faults.add_minor(path, std::format("it has {} more than it needs", use.count(clusters.size() - need)),
                             "they are given back")) {
          set_next(faults.disk(), clusters[need - 1], kEnd);
        }
      }
    }
  }
  // A folder begins with itself and the one above.
  void check_dots(const std::string& path, std::uint32_t first, std::uint32_t above, Faults& faults) const {
    for (const std::uint64_t n : {0, 1}) {
      const auto at = place(first) + n * 32;
      const auto e = source_->bytes(at, 32);
      const auto right = n == 0 ? first : above;
      if (e[0] != '.' || e[1] != (n == 0 ? ' ' : '.') || first_cluster(e) == right) {
        continue;
      }
      if (faults.add(path, n == 0 ? "it doesn't know where it is itself" : "its way back to the folder above is wrong",
                     "that is put right")) {
        std::array<std::uint8_t, 2> half{};
        put16(half, 0, right & 0xFFFF);
        faults.disk().write(*source_, at + 26, half);
        if (l_.bits == 32) {
          put16(half, 0, right >> 16);
          faults.disk().write(*source_, at + 20, half);
        }
      }
    }
  }

  struct Slot {
    std::vector<std::uint64_t> places; // of the folder's entries
    std::size_t first_long = 0, own = 0;
  };

  [[nodiscard]] std::uint64_t place(std::uint32_t cluster) const { return l_.data + (cluster - 2ull) * l_.cluster; }
  // Where each entry of a folder is.
  [[nodiscard]] std::vector<std::uint64_t> places(const FileEntry* folder) const {
    std::vector<std::uint64_t> out;
    if (folder == nullptr && l_.bits != 32) {
      for (std::uint32_t i = 0; i < l_.root_entries; ++i) {
        out.push_back(l_.root + i * 32ull);
      }
      return out;
    }
    std::set<std::uint32_t> seen;
    for (auto c = folder != nullptr ? static_cast<std::uint32_t>(folder->where) : l_.root_cluster;
         c >= 2 && c < l_.clusters + 2 && seen.insert(c).second; c = next(c)) {
      for (std::uint32_t i = 0; i < l_.cluster; i += 32) {
        out.push_back(place(c) + i);
      }
    }
    return out;
  }
  // A name in eight letters and three that nothing in the folder has.
  [[nodiscard]] Name new_name(const FileEntry* folder, std::string_view wanted) const {
    const auto [stem, extension] = split_name(wanted);
    constexpr std::string_view kForbidden = ".\"/\\[]:|<>+=;,*?";
    auto base = upper(plain_letters(stem, kForbidden)), end = upper(plain_letters(extension, kForbidden));
    if (base.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    end.resize(std::min<std::size_t>(end.size(), 3));
    const bool cut = base.size() > 8;
    std::set<std::string> there;
    const auto pack = [&](const std::string& b) {
      Name n{};
      n.fill(' ');
      std::ranges::copy(b, n.begin());
      std::ranges::copy(end, n.begin() + 8);
      return n;
    };
    for (const auto at : places(folder)) {
      const auto e = source_->bytes(at, 32);
      if (e[0] == 0) {
        break;
      }
      if (e[0] != 0xE5 && (e[11] & 0x3F) != 0x0F) {
        there.emplace(e.begin(), e.begin() + 11);
      }
    }
    const auto is_there = [&](const Name& n) { return there.contains(std::string(n.begin(), n.end())); };
    if (!cut) {
      const auto n = pack(base);
      if (is_there(n)) {
        throw std::runtime_error("there is a file called \"" + shown(n) + "\" on it already");
      }
      return n;
    }
    for (int i = 1; i < 1000; ++i) { // as Windows shortens a name
      const auto tail = "~" + std::to_string(i);
      const auto n = pack(base.substr(0, 8 - tail.size()) + tail);
      if (!is_there(n)) {
        return n;
      }
    }
    throw std::runtime_error("the folder has too many names like that");
  }
  [[nodiscard]] static std::array<std::uint8_t, 32> n_entry(const Name& name) {
    std::array<std::uint8_t, 32> e{};
    std::ranges::copy(name, e.begin());
    return e;
  }
  [[nodiscard]] static std::string shown(const Name& name) { return short_name(n_entry(name)); }
  static void put16(std::span<std::uint8_t> d, std::size_t at, std::uint32_t v) {
    d[at] = static_cast<std::uint8_t>(v);
    d[at + 1] = static_cast<std::uint8_t>(v >> 8);
  }
  [[nodiscard]] static std::array<std::uint8_t, 32>
  entry(const Name& name, std::uint8_t attributes, std::uint32_t cluster, std::uint32_t size, std::string_view date) {
    auto e = n_entry(name);
    e[11] = attributes;
    std::uint32_t day = 1 << 5 | 1, time = 0; // the first of 1980
    if (date.size() >= 19) {
      const auto n = [&](std::size_t at, std::size_t count) {
        std::uint32_t v = 0;
        for (const char c : date.substr(at, count)) {
          v = v * 10 + static_cast<std::uint32_t>(c >= '0' && c <= '9' ? c - '0' : 0);
        }
        return v;
      };
      if (n(0, 4) >= 1980 && n(0, 4) < 2108) {
        day = (n(0, 4) - 1980) << 9 | n(5, 2) << 5 | n(8, 2);
        time = n(11, 2) << 11 | n(14, 2) << 5 | n(17, 2) / 2;
      }
    }
    put16(e, 22, time);
    put16(e, 24, day);
    put16(e, 26, cluster & 0xFFFF);
    put16(e, 20, cluster >> 16);
    put16(e, 28, size & 0xFFFF);
    put16(e, 30, size >> 16);
    return e;
  }
  void put_entry(EditSource& disk, const FileEntry* folder, const Name& name, std::uint8_t attributes,
                 std::uint32_t cluster, std::uint32_t size, std::string_view date) const {
    const auto e = entry(name, attributes, cluster, size, date);
    const auto all = places(folder);
    for (std::size_t i = 0; i < all.size(); ++i) {
      const auto first = source_->bytes(all[i], 1)[0];
      if (first != 0 && first != 0xE5) {
        continue;
      }
      disk.write(*source_, all[i], e);
      if (first == 0 && i + 1 < all.size()) { // the end moves on, and what is after it may never have been cleared
        disk.write(*source_, all[i + 1], std::array<std::uint8_t, 1>{0});
      }
      return;
    }
    if (folder == nullptr && l_.bits != 32) {
      throw std::runtime_error("the disk's top folder is full");
    }
    // another cluster for the folder
    auto last = folder != nullptr ? static_cast<std::uint32_t>(folder->where) : l_.root_cluster;
    for (std::set<std::uint32_t> seen; next(last) < l_.clusters + 2 && seen.insert(last).second;) {
      last = next(last);
    }
    const auto more = allocate(disk, 1)[0];
    disk.write(*source_, place(more), std::vector<std::uint8_t>(l_.cluster));
    disk.write(*source_, place(more), e);
    set_next(disk, last, more);
  }
  [[nodiscard]] Slot find_entry(const FileEntry* folder, const FileEntry& file) const {
    Slot slot{places(folder)};
    std::optional<std::size_t> first_long;
    std::u16string long_name;
    for (std::size_t i = 0; i < slot.places.size(); ++i) {
      const auto e = source_->bytes(slot.places[i], 32);
      if (e[0] == 0) {
        break;
      }
      if (e[0] == 0xE5) {
        first_long.reset();
        continue;
      }
      if ((e[11] & 0x3F) == 0x0F) {
        first_long = first_long && (e[0] & 0x40) == 0 ? *first_long : i;
        continue;
      }
      // the same start and size, and the same name, long or short
      const bool own = (e[11] & 0x08) == 0 && e[0] != '.' && first_cluster(e) == file.where &&
                       (file.folder || le32(e, 28) == file.size) &&
                       (first_long || (l_.human ? human_name(e) : short_name(e)) == file.name);
      if (own) {
        slot.own = i;
        slot.first_long = first_long.value_or(i);
        return slot;
      }
      first_long.reset();
    }
    throw std::runtime_error("\"" + file.name + "\" isn't there");
  }
  // Takes free clusters and chains them.
  [[nodiscard]] std::vector<std::uint32_t> allocate(EditSource& disk, std::size_t count) const {
    std::vector<std::uint32_t> out;
    for (std::uint32_t c = 2; c < l_.clusters + 2 && out.size() < count; ++c) {
      if (next(c) == 0) {
        out.push_back(c);
      }
    }
    if (out.size() < count) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
      set_next(disk, out[i], i + 1 < out.size() ? out[i + 1] : 0x0FFFFFFF);
    }
    forget_free(disk);
    return out;
  }
  // In every copy of the table.
  void set_next(EditSource& disk, std::uint32_t cluster, std::uint32_t value) const {
    const auto copies = std::max<std::uint64_t>(1, (l_.root - l_.fat) / l_.fat_bytes);
    for (std::uint64_t n = 0; n < copies; ++n) {
      const auto fat = l_.fat + n * l_.fat_bytes;
      if (l_.bits == 12) {
        const auto at = fat + cluster + cluster / 2;
        const auto old = le16(source_->bytes(at, 2), 0);
        const auto v = (cluster & 1) != 0 ? (old & 0xF) | (value & 0xFFF) << 4 : (old & 0xF000) | (value & 0xFFF);
        disk.write(*source_, at, std::array{static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8)});
      } else if (l_.bits == 16) {
        disk.write(*source_, fat + cluster * 2ull,
                   std::array{static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8)});
      } else {
        const auto at = fat + cluster * 4ull;
        const auto v = (le32(source_->bytes(at, 4), 0) & 0xF0000000) | (value & 0x0FFFFFFF);
        disk.write(*source_, at,
                   std::array{static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8),
                              static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 24)});
      }
    }
  }
  // FAT32 keeps a count of free clusters aside: "unknown" makes the system count them again.
  void forget_free(EditSource& disk) const {
    if (l_.bits != 32) {
      return;
    }
    const auto at = std::uint64_t{le16(source_->bytes(48, 2), 0)} * l_.sector;
    if (at != 0 && le32(source_->bytes(at, 4), 0) == 0x41615252) {
      constexpr std::array<std::uint8_t, 8> kUnknown = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
      disk.write(*source_, at + 488, kUnknown);
    }
  }

  [[nodiscard]] std::uint32_t first_cluster(std::span<const std::uint8_t> e) const {
    return le16(e, 26) | (l_.bits == 32 ? le16(e, 20) << 16 : 0);
  }
  // The entry for a cluster: 0 free, 0xFFFFFFFF the end of a file.
  [[nodiscard]] std::uint32_t next(std::uint32_t cluster) const {
    std::uint32_t value = 0, last = 0;
    if (l_.bits == 12) {
      const auto b = source_->bytes(l_.fat + cluster + cluster / 2, 2);
      value = (cluster & 1) != 0 ? le16(b, 0) >> 4 : le16(b, 0) & 0xFFF;
      last = 0xFF8;
    } else if (l_.bits == 16) {
      value = le16(source_->bytes(l_.fat + cluster * 2ull, 2), 0);
      last = 0xFFF8;
    } else {
      value = le32(source_->bytes(l_.fat + cluster * 4ull, 4), 0) & 0x0FFFFFFF;
      last = 0x0FFFFFF8;
    }
    return value >= last ? 0xFFFFFFFF : value;
  }
  // The clusters from `first` on, until there are `wanted` bytes or the file ends.
  [[nodiscard]] FileData chain(std::uint32_t first, std::uint64_t wanted) const {
    FileData data;
    std::set<std::uint32_t> seen;
    for (std::uint32_t c = first; data.bytes.size() < wanted && c != 0xFFFFFFFF; c = next(c)) {
      if (c < 2 || c >= l_.clusters + 2) {
        data.problem = "its chain of clusters leads off the disk";
        break;
      }
      if (!seen.insert(c).second) {
        data.problem = "its chain of clusters loops";
        break;
      }
      const auto at = data.bytes.size();
      data.bytes.resize(at + l_.cluster);
      if (!source_->read(l_.data + (c - 2ull) * l_.cluster, std::span(data.bytes).subspan(at))) {
        data.bad.push_back({at, l_.cluster});
      }
    }
    return data;
  }
  // Each entry of a folder, with its long name (Windows 95's) if it has one.
  template <typename F>
  void walk(const FileEntry* folder, F&& each) const {
    constexpr std::uint64_t kLargest = 65536ull * 32;
    const bool top = folder == nullptr;
    const auto d = top && l_.bits != 32
                       ? source_->bytes(l_.root, std::size_t{l_.root_entries} * 32)
                       : chain(top ? l_.root_cluster : static_cast<std::uint32_t>(folder->where), kLargest).bytes;
    std::u16string long_name;
    for (std::size_t i = 0; i + 32 <= d.size() && d[i] != 0; i += 32) {
      const auto e = std::span(d).subspan(i, 32);
      if (e[0] == 0xE5) {
        long_name.clear();
        continue;
      }
      if ((e[11] & 0x3F) == 0x0F) {
        std::u16string part;
        for (const std::size_t at : {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30}) {
          part += static_cast<char16_t>(le16(e, at));
        }
        if ((e[0] & 0x40) != 0) {
          long_name.clear();
        }
        long_name.insert(0, part);
        continue;
      }
      long_name.resize(std::min(long_name.size(), long_name.find(u'\0')));
      each(e, utf8(long_name));
      long_name.clear();
    }
  }

  std::shared_ptr<const Source> source_;
  Layout l_;
};

} // namespace

std::unique_ptr<FilingSystem> open_fat(std::shared_ptr<const Source> source) {
  for (const auto& layout : {from_boot_sector(*source), from_media_byte(*source)}) {
    if (layout) {
      if (auto fat = std::make_unique<Fat>(source, *layout); fat->plausible()) {
        return fat;
      }
    }
  }
  return nullptr;
}

} // namespace vitrine::media

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from Microsoft's "FAT32 File System Specification" (2000).

#include "devices/storage/sd_card/fat_volume.h"

#include <algorithm>
#include <array>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kSector = DiskImage::kSectorBytes;
constexpr std::uint32_t kEntry = 32;
constexpr std::uint32_t kEntriesPerSector = kSector / kEntry;
constexpr std::uint32_t kMostEntries = 65'536;
constexpr std::uint32_t kFirstCluster = 2;
constexpr std::uint32_t kEndOfChain = 0x0FFFFFFF;
constexpr std::uint32_t kLongPart = 13;
constexpr std::size_t kLongestName = 255;

constexpr int kReadOnly = 0x01;
constexpr int kVolumeLabel = 0x08;
constexpr int kLongName = 0x0F;
constexpr int kFolder = 0x10;
constexpr int kArchive = 0x20;
constexpr int kDeleted = 0xE5;

constexpr std::array<std::size_t, kLongPart> kLongPlaces{1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};

std::uint32_t word(std::span<const std::uint8_t> data, std::size_t at) {
  return data[at] | (static_cast<std::uint32_t>(data[at + 1]) << 8);
}
std::uint32_t double_word(std::span<const std::uint8_t> data, std::size_t at) {
  return word(data, at) | (word(data, at + 2) << 16);
}
void put_word(std::span<std::uint8_t> data, std::size_t at, std::uint32_t value) {
  data[at] = static_cast<std::uint8_t>(value);
  data[at + 1] = static_cast<std::uint8_t>(value >> 8);
}
void put_double_word(std::span<std::uint8_t> data, std::size_t at, std::uint32_t value) {
  put_word(data, at, value);
  put_word(data, at + 2, value >> 16);
}

char upper(char letter) { return letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter; }
char lower(char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter; }

bool same_name(std::string_view first, std::string_view second) {
  return std::ranges::equal(first, second, {}, upper, upper);
}

// Thirteen letters of a long name; those outside ASCII become "?".
std::string long_part(std::span<const std::uint8_t> entry) {
  std::string part;
  for (const std::size_t at : kLongPlaces) {
    const std::uint32_t letter = word(entry, at);
    if (letter == 0) {
      break;
    }
    part += letter < 0x80 ? static_cast<char>(letter) : '?';
  }
  return part;
}

// With `cases`, the letters that Windows NT marks as small are.
std::string short_name(std::span<const std::uint8_t> entry, bool cases) {
  const auto text = [&](std::size_t at, std::size_t size, int small) {
    std::string part;
    for (std::size_t index = at; index < at + size && entry[index] != ' '; ++index) {
      const auto letter = static_cast<char>(entry[index]);
      part += cases && (entry[12] & small) != 0 ? lower(letter) : letter;
    }
    return part;
  };
  const std::string extension = text(8, 3, 0x10);
  const std::string stem = text(0, 8, 0x08);
  return extension.empty() ? stem : stem + "." + extension;
}

std::uint8_t name_sum(std::string_view packed) {
  std::uint8_t sum = 0;
  for (const char letter : packed) {
    sum = static_cast<std::uint8_t>(((sum & 1) << 7) + (sum >> 1) + static_cast<std::uint8_t>(letter));
  }
  return sum;
}

bool allowed_in_short_name(char letter) {
  constexpr std::string_view kSigns = "$%'-_@~`!(){}^#&";
  return (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9') ||
         kSigns.find(letter) != std::string_view::npos;
}

bool good_name(std::string_view name) {
  constexpr std::string_view kForbidden = "\"*:<>?|/\\\x7F";
  return !name.empty() && name.size() <= kLongestName && name != "." && name != ".." && name.back() != '.' &&
         name.back() != ' ' && std::ranges::none_of(name, [&](char letter) {
           return static_cast<unsigned char>(letter) < ' ' || kForbidden.find(letter) != std::string_view::npos;
         });
}

// The eleven characters of a short name, and whether that is all there is to the name.
struct Packed {
  std::string name;
  bool whole = true;
};
Packed pack(std::string_view name, const std::vector<FatFile>& others) {
  constexpr std::size_t kStem = 8;
  constexpr std::size_t kExtension = 3;
  Packed packed;
  const auto squeeze = [&](std::string_view part, std::size_t most) {
    std::string out;
    for (const char letter : part) {
      packed.whole = packed.whole && allowed_in_short_name(letter) && out.size() < most;
      if (allowed_in_short_name(upper(letter)) && out.size() < most) {
        out += upper(letter);
      }
    }
    return out;
  };
  const std::size_t dot = name.rfind('.');
  const std::string stem = squeeze(name.substr(0, dot), kStem);
  std::string extension =
      squeeze(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1), kExtension);
  packed.whole = packed.whole && !stem.empty();
  const auto padded = [&](std::string text, bool full) {
    const std::string shown = extension.empty() ? text : text + "." + extension;
    const bool taken =
        !full && std::ranges::any_of(others, [&](const FatFile& other) { return same_name(other.short_name, shown); });
    text.resize(kStem, ' ');
    std::string end = extension;
    end.resize(kExtension, ' ');
    return taken ? std::string() : text + end;
  };
  if (packed.whole) {
    packed.name = padded(stem, true);
    return packed;
  }
  for (std::size_t number = 1; packed.name.empty(); ++number) {
    const std::string tail = "~" + std::to_string(number);
    packed.name = padded(stem.substr(0, kStem - tail.size()) + tail, false);
  }
  return packed;
}

using EntryBytes = std::array<std::uint8_t, kEntry>;

EntryBytes entry_of(const FatFile& file, std::string_view packed) {
  EntryBytes entry{};
  std::ranges::transform(packed, entry.begin(), [](char letter) { return static_cast<std::uint8_t>(letter); });
  entry[11] = file.attributes;
  put_word(entry, 14, file.time);
  put_word(entry, 16, file.date);
  put_word(entry, 18, file.date);
  put_word(entry, 20, file.cluster >> 16);
  put_word(entry, 22, file.time);
  put_word(entry, 24, file.date);
  put_word(entry, 26, file.cluster);
  put_double_word(entry, 28, file.size);
  return entry;
}

} // namespace

FatVolume::FatVolume(const DiskImage& card) : card_(card) {
  constexpr std::size_t kFirstPartition = 446;
  DiskImage::Sector sector{};
  if (!card_.read(0, sector) || describe(sector, 0)) {
    return;
  }
  const std::uint32_t start = double_word(sector, kFirstPartition + 8);
  if (start != 0 && card_.read(start, sector)) {
    describe(sector, start);
  }
}

FatVolume::FatVolume(DiskImage& card) : FatVolume(std::as_const(card)) { writable_ = &card; }

bool FatVolume::describe(std::span<const std::uint8_t> boot, std::uint32_t start) {
  constexpr std::uint32_t kFewestFor16 = 4'085;
  constexpr std::uint32_t kFewestFor32 = 65'525;
  const std::uint32_t cluster = boot[13];
  const std::uint32_t reserved = word(boot, 14);
  if (word(boot, 510) != 0xAA55 || word(boot, 11) != kSector || cluster == 0 || (cluster & (cluster - 1)) != 0 ||
      boot[16] == 0 || reserved == 0) {
    return false;
  }
  const std::uint32_t short_table = word(boot, 22);
  table_sectors_ = short_table != 0 ? short_table : double_word(boot, 36);
  tables_ = boot[16];
  root_entries_ = word(boot, 17);
  const std::uint32_t root_sectors = (root_entries_ + kEntriesPerSector - 1) / kEntriesPerSector;
  const std::uint64_t before = reserved + static_cast<std::uint64_t>(tables_) * table_sectors_ + root_sectors;
  const std::uint32_t total = word(boot, 19) != 0 ? word(boot, 19) : double_word(boot, 32);
  if (table_sectors_ == 0 || total <= before) {
    return false;
  }
  const auto clusters = static_cast<std::uint32_t>((total - before) / cluster);
  fat32_ = clusters >= kFewestFor32 || short_table == 0;
  if (clusters < kFewestFor16) {
    return false; // FAT12, which no card has
  }
  const std::uint32_t links = table_sectors_ * static_cast<std::uint32_t>(kSector) / (fat32_ ? 4 : 2);
  clusters_ = std::min(clusters, links - kFirstCluster);
  sectors_per_cluster_ = cluster;
  table_ = static_cast<std::uint64_t>(start) + reserved;
  root_sector_ = table_ + static_cast<std::uint64_t>(tables_) * table_sectors_;
  data_ = root_sector_ + root_sectors;
  root_ = fat32_ ? double_word(boot, 44) : 0;
  information_ = fat32_ && word(boot, 48) != 0 && word(boot, 48) < reserved ? start + word(boot, 48) : 0;
  return true;
}

FatFile FatVolume::root() const {
  FatFile file;
  file.attributes = kFolder;
  file.cluster = root_;
  return file;
}

// ---- the table ----

std::uint64_t FatVolume::sector_of(std::uint32_t cluster) const {
  return data_ + static_cast<std::uint64_t>(cluster - kFirstCluster) * sectors_per_cluster_;
}

std::uint32_t FatVolume::next(std::uint32_t cluster) const {
  const std::uint32_t width = fat32_ ? 4 : 2;
  const std::uint32_t links = static_cast<std::uint32_t>(kSector) / width;
  DiskImage::Sector sector{};
  if (!card_.read(table_ + cluster / links, sector)) {
    return kEndOfChain;
  }
  const std::size_t at = static_cast<std::size_t>(cluster % links) * width;
  return fat32_ ? double_word(sector, at) & kEndOfChain : word(sector, at);
}

void FatVolume::link(std::uint32_t cluster, std::uint32_t value) {
  const std::uint32_t width = fat32_ ? 4 : 2;
  const std::uint32_t links = static_cast<std::uint32_t>(kSector) / width;
  const std::size_t at = static_cast<std::size_t>(cluster % links) * width;
  for (std::uint32_t copy = 0; copy < tables_; ++copy) {
    const std::uint64_t place = table_ + static_cast<std::uint64_t>(copy) * table_sectors_ + cluster / links;
    DiskImage::Sector sector{};
    if (!card_.read(place, sector)) {
      return;
    }
    if (fat32_) {
      put_double_word(sector, at, (double_word(sector, at) & ~kEndOfChain) | value);
    } else {
      put_word(sector, at, value);
    }
    writable_->write(place, sector);
  }
}

std::uint32_t FatVolume::allocate(std::uint32_t after) {
  std::uint32_t start = after + 1;
  if (after == 0 && information_ != 0) {
    DiskImage::Sector sector{};
    card_.read(information_, sector);
    start = double_word(sector, 492);
  }
  if (!in_chain(start)) {
    start = kFirstCluster;
  }
  std::uint32_t cluster = start;
  while (next(cluster) != 0) {
    ++cluster;
    if (!in_chain(cluster)) {
      cluster = kFirstCluster;
    }
    if (cluster == start) {
      return 0;
    }
  }
  link(cluster, kEndOfChain);
  if (after != 0) {
    link(after, cluster);
  }
  count_free(-1, cluster);
  return cluster;
}

void FatVolume::free_chain(std::uint32_t cluster) {
  int count = 0;
  while (in_chain(cluster)) {
    const std::uint32_t following = next(cluster);
    link(cluster, 0);
    ++count;
    cluster = following;
  }
  if (count > 0) {
    count_free(count, 0);
  }
}

void FatVolume::count_free(int change, std::uint32_t last) {
  constexpr std::uint32_t kUnknown = 0xFFFFFFFF;
  DiskImage::Sector sector{};
  if (information_ == 0 || !card_.read(information_, sector) || double_word(sector, 484) != 0x61417272) {
    return;
  }
  const std::uint32_t free = double_word(sector, 488);
  if (free != kUnknown) {
    put_double_word(sector, 488, free + static_cast<std::uint32_t>(change));
  }
  if (last != 0) {
    put_double_word(sector, 492, last);
  }
  writable_->write(information_, sector);
}

bool FatVolume::clear_cluster(std::uint32_t cluster) {
  const DiskImage::Sector empty{};
  bool good = true;
  for (std::uint32_t index = 0; index < sectors_per_cluster_; ++index) {
    good = writable_->write(sector_of(cluster) + index, empty) && good;
  }
  return good;
}

// ---- folders ----

std::optional<std::uint64_t> FatVolume::entry_sector(std::uint32_t folder, std::uint32_t entry) const {
  std::uint32_t sector = entry / kEntriesPerSector;
  if (fixed_root(folder)) {
    return entry < root_entries_ ? std::optional(root_sector_ + sector) : std::nullopt;
  }
  if (entry >= kMostEntries) {
    return std::nullopt;
  }
  for (; sector >= sectors_per_cluster_ && in_chain(folder); sector -= sectors_per_cluster_) {
    folder = next(folder);
  }
  return in_chain(folder) ? std::optional(sector_of(folder) + sector) : std::nullopt;
}

std::vector<FatFile> FatVolume::files_in(std::uint32_t folder) const {
  std::vector<FatFile> files;
  std::string long_name;
  std::uint32_t parts = 0;
  DiskImage::Sector sector{};
  for (std::uint32_t index = 0;; ++index) {
    if (index % kEntriesPerSector == 0) {
      const auto place = entry_sector(folder, index);
      if (!place || !card_.read(*place, sector)) {
        break;
      }
    }
    const auto entry = std::span(sector).subspan(static_cast<std::size_t>(index % kEntriesPerSector) * kEntry, kEntry);
    if (entry[0] == 0) {
      break;
    }
    const int attributes = entry[11];
    if (entry[0] != kDeleted && (attributes & 0x3F) == kLongName) {
      long_name.insert(0, long_part(entry)); // the last part comes first
      ++parts;
      continue;
    }
    std::string whole = std::exchange(long_name, {});
    const std::uint32_t entries = std::exchange(parts, 0) + 1;
    if (entry[0] == kDeleted || (attributes & kVolumeLabel) != 0 || entry[0] == '.') {
      continue;
    }
    FatFile file;
    file.name = whole.empty() ? short_name(entry, true) : std::move(whole);
    file.short_name = short_name(entry, false);
    file.attributes = entry[11];
    file.time = static_cast<std::uint16_t>(word(entry, 22));
    file.date = static_cast<std::uint16_t>(word(entry, 24));
    file.size = double_word(entry, 28);
    file.cluster = (fat32_ ? word(entry, 20) << 16 : 0) | word(entry, 26);
    file.place = {folder, index};
    file.entries = entries;
    files.push_back(std::move(file));
  }
  return files;
}

std::optional<FatFile> FatVolume::find(std::string_view path) const {
  if (!good()) {
    return std::nullopt;
  }
  FatFile file = root();
  while (!path.empty()) {
    const std::size_t slash = std::min(path.find('/'), path.size());
    const std::string_view name = path.substr(0, slash);
    path.remove_prefix(std::min(slash + 1, path.size()));
    if (name.empty()) {
      continue;
    }
    if (!file.folder()) {
      return std::nullopt;
    }
    auto files = files_in(file.cluster);
    const auto found = std::ranges::find_if(files, [&](const FatFile& candidate) {
      return same_name(candidate.name, name) || same_name(candidate.short_name, name);
    });
    if (found == files.end()) {
      return std::nullopt;
    }
    file = std::move(*found);
  }
  return file;
}

std::optional<std::vector<FatFile>> FatVolume::list(std::string_view path) const {
  const auto folder = find(path);
  return folder && folder->folder() ? std::optional(files_in(folder->cluster)) : std::nullopt;
}

std::optional<FatFile> FatVolume::at(FatPlace place) const {
  DiskImage::Sector sector{};
  const auto from = good() ? entry_sector(place.folder, place.entry) : std::nullopt;
  if (!from || !card_.read(*from, sector)) {
    return std::nullopt;
  }
  const auto entry =
      std::span(sector).subspan(static_cast<std::size_t>(place.entry % kEntriesPerSector) * kEntry, kEntry);
  if (entry[0] == 0 || entry[0] == kDeleted || (entry[11] & kVolumeLabel) != 0) {
    return std::nullopt;
  }
  FatFile file;
  file.name = file.short_name = short_name(entry, false);
  file.attributes = entry[11];
  file.time = static_cast<std::uint16_t>(word(entry, 22));
  file.date = static_cast<std::uint16_t>(word(entry, 24));
  file.size = double_word(entry, 28);
  file.cluster = (fat32_ ? word(entry, 20) << 16 : 0) | word(entry, 26);
  file.place = place;
  return file;
}

std::optional<FatFile> FatVolume::parent(std::string_view& path) const {
  while (!path.empty() && path.back() == '/') {
    path.remove_suffix(1);
  }
  const std::size_t slash = path.rfind('/');
  const std::string_view folder = slash == std::string_view::npos ? std::string_view{} : path.substr(0, slash);
  if (slash != std::string_view::npos) {
    path.remove_prefix(slash + 1);
  }
  auto found = find(folder);
  return found && found->folder() ? found : std::nullopt;
}

bool FatVolume::write_entry(FatPlace place, std::span<const std::uint8_t> entry) {
  DiskImage::Sector sector{};
  const auto from = entry_sector(place.folder, place.entry);
  if (!from || !card_.read(*from, sector)) {
    return false;
  }
  std::ranges::copy(entry, sector.begin() + static_cast<std::ptrdiff_t>(place.entry % kEntriesPerSector) * kEntry);
  return writable_->write(*from, sector);
}

// A file's size, start and time as they now are, into its entry.
bool FatVolume::update(const FatFile& file) {
  DiskImage::Sector sector{};
  const auto from = entry_sector(file.place.folder, file.place.entry);
  if (!from || !card_.read(*from, sector)) {
    return false;
  }
  const auto entry =
      std::span(sector).subspan(static_cast<std::size_t>(file.place.entry % kEntriesPerSector) * kEntry, kEntry);
  entry[11] = file.attributes;
  put_word(entry, 18, file.date);
  put_word(entry, 20, file.cluster >> 16);
  put_word(entry, 22, file.time);
  put_word(entry, 24, file.date);
  put_word(entry, 26, file.cluster);
  put_double_word(entry, 28, file.size);
  return writable_->write(*from, sector);
}

std::optional<std::uint32_t> FatVolume::room_for(std::uint32_t folder, std::uint32_t count) {
  std::uint32_t run = 0;
  DiskImage::Sector sector{};
  for (std::uint32_t index = 0; index < kMostEntries; ++index) {
    if (index % kEntriesPerSector == 0) {
      auto place = entry_sector(folder, index);
      if (!place) {
        if (fixed_root(folder)) {
          return std::nullopt;
        }
        std::uint32_t last = folder;
        for (std::uint32_t following = next(last); in_chain(following); following = next(last)) {
          last = following;
        }
        const std::uint32_t added = allocate(last);
        if (added == 0 || !clear_cluster(added)) {
          return std::nullopt;
        }
        place = sector_of(added);
      }
      if (!card_.read(*place, sector)) {
        return std::nullopt;
      }
    }
    const int first = sector[static_cast<std::size_t>(index % kEntriesPerSector) * kEntry];
    run = first == 0 || first == kDeleted ? run + 1 : 0;
    if (run == count) {
      return index + 1 - count;
    }
  }
  return std::nullopt;
}

FatResult FatVolume::add(const FatFile& folder, std::string_view name, FatFile& file) {
  if (!good_name(name)) {
    return FatResult::kBadName;
  }
  const Packed packed = pack(name, files_in(folder.cluster));
  const auto parts = packed.whole ? 0 : static_cast<std::uint32_t>((name.size() + kLongPart - 1) / kLongPart);
  const auto first = room_for(folder.cluster, parts + 1);
  if (!first) {
    return FatResult::kFull;
  }
  for (std::uint32_t index = 0; index < parts; ++index) {
    const std::uint32_t part = parts - index; // the last part comes first
    EntryBytes entry{};
    entry[0] = static_cast<std::uint8_t>(part | (index == 0 ? 0x40u : 0u));
    entry[11] = kLongName;
    entry[13] = name_sum(packed.name);
    for (std::size_t letter = 0; letter < kLongPart; ++letter) {
      const std::size_t at = static_cast<std::size_t>(part - 1) * kLongPart + letter;
      std::uint32_t code = 0xFFFF;
      if (at < name.size()) {
        const auto byte = static_cast<std::uint8_t>(name[at]);
        code = byte < 0x80 ? byte : static_cast<std::uint8_t>('_');
      } else if (at == name.size()) {
        code = 0;
      }
      put_word(entry, kLongPlaces[letter], code);
    }
    write_entry({folder.cluster, *first + index}, entry);
  }
  file.name = name;
  file.place = {folder.cluster, *first + parts};
  file.entries = parts + 1;
  return write_entry(file.place, entry_of(file, packed.name)) ? FatResult::kDone : FatResult::kDenied;
}

void FatVolume::erase_entries(const FatFile& file) {
  for (std::uint32_t index = 0; index < file.entries; ++index) {
    const FatPlace place{file.place.folder, file.place.entry - index};
    DiskImage::Sector sector{};
    const auto from = entry_sector(place.folder, place.entry);
    if (from && card_.read(*from, sector)) {
      sector[static_cast<std::size_t>(place.entry % kEntriesPerSector) * kEntry] = kDeleted;
      writable_->write(*from, sector);
    }
  }
}

// ---- files ----

std::vector<FatVolume::Stretch> FatVolume::stretches(const FatFile& file) const {
  std::vector<Stretch> out;
  std::uint32_t left = (file.size + static_cast<std::uint32_t>(kSector) - 1) / static_cast<std::uint32_t>(kSector);
  for (std::uint32_t cluster = file.cluster; left > 0 && in_chain(cluster); cluster = next(cluster)) {
    const auto first = static_cast<std::uint32_t>(sector_of(cluster));
    const std::uint32_t sectors = std::min(left, sectors_per_cluster_);
    if (!out.empty() && out.back().first + out.back().sectors == first) {
      out.back().sectors += sectors;
    } else {
      out.push_back({first, sectors});
    }
    left -= sectors;
  }
  return out;
}

std::size_t FatVolume::read(const FatFile& file, std::uint32_t offset, std::span<std::uint8_t> bytes) const {
  if (offset >= file.size) {
    return 0;
  }
  const std::size_t wanted = std::min<std::size_t>(bytes.size(), file.size - offset);
  const std::uint32_t cluster_bytes = sectors_per_cluster_ * static_cast<std::uint32_t>(kSector);
  std::uint32_t cluster = file.cluster;
  for (std::uint32_t skip = offset / cluster_bytes; skip > 0 && in_chain(cluster); --skip) {
    cluster = next(cluster);
  }
  std::size_t done = 0;
  std::uint32_t within = offset % cluster_bytes;
  while (done < wanted && in_chain(cluster)) {
    DiskImage::Sector sector{};
    if (!card_.read(sector_of(cluster) + within / kSector, sector)) {
      break;
    }
    const std::size_t from = within % kSector;
    const std::size_t count = std::min(kSector - from, wanted - done);
    std::copy_n(sector.begin() + static_cast<std::ptrdiff_t>(from), count,
                bytes.begin() + static_cast<std::ptrdiff_t>(done));
    done += count;
    within += static_cast<std::uint32_t>(count);
    if (within == cluster_bytes) {
      within = 0;
      cluster = next(cluster);
    }
  }
  return done;
}

std::size_t FatVolume::write(FatFile& file, std::uint32_t offset, std::span<const std::uint8_t> bytes, FatTime now) {
  if (writable_ == nullptr || file.folder() || bytes.empty()) {
    return 0;
  }
  const std::uint32_t cluster_bytes = sectors_per_cluster_ * static_cast<std::uint32_t>(kSector);
  if (file.cluster == 0) {
    file.cluster = allocate(0);
  }
  std::uint32_t cluster = file.cluster;
  const auto advance = [&] {
    const std::uint32_t following = next(cluster);
    cluster = in_chain(following) ? following : allocate(cluster);
  };
  for (std::uint32_t skip = offset / cluster_bytes; skip > 0 && cluster != 0; --skip) {
    advance();
  }
  std::size_t done = 0;
  std::uint32_t within = offset % cluster_bytes;
  while (done < bytes.size() && cluster != 0) {
    const std::uint64_t place = sector_of(cluster) + within / kSector;
    DiskImage::Sector sector{};
    if (!card_.read(place, sector)) {
      break;
    }
    const std::size_t from = within % kSector;
    const std::size_t count = std::min(kSector - from, bytes.size() - done);
    std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(done), count,
                sector.begin() + static_cast<std::ptrdiff_t>(from));
    writable_->write(place, sector);
    done += count;
    within += static_cast<std::uint32_t>(count);
    if (within == cluster_bytes && done < bytes.size()) {
      within = 0;
      advance();
    }
  }
  if (done > 0) {
    file.size = std::max(file.size, offset + static_cast<std::uint32_t>(done));
  }
  file.date = now.date;
  file.time = now.time;
  update(file);
  return done;
}

FatResult FatVolume::create(std::string_view path, FatTime now, FatFile& made) {
  if (writable_ == nullptr || !good()) {
    return FatResult::kNoCard;
  }
  if (auto existing = find(path)) {
    if (existing->folder() || (existing->attributes & kReadOnly) != 0) {
      return FatResult::kDenied;
    }
    free_chain(existing->cluster);
    existing->cluster = 0;
    existing->size = 0;
    existing->date = now.date;
    existing->time = now.time;
    made = std::move(*existing);
    return update(made) ? FatResult::kDone : FatResult::kDenied;
  }
  const auto folder = parent(path);
  if (!folder) {
    return FatResult::kNotFound;
  }
  made = {};
  made.attributes = kArchive;
  made.date = now.date;
  made.time = now.time;
  return add(*folder, path, made);
}

FatResult FatVolume::make_folder(std::string_view path, FatTime now) {
  if (writable_ == nullptr || !good()) {
    return FatResult::kNoCard;
  }
  if (find(path)) {
    return FatResult::kExists;
  }
  const auto folder = parent(path);
  if (!folder) {
    return FatResult::kNotFound;
  }
  if (!good_name(path)) {
    return FatResult::kBadName;
  }
  FatFile made;
  made.attributes = kFolder;
  made.date = now.date;
  made.time = now.time;
  made.cluster = allocate(0);
  if (made.cluster == 0) {
    return FatResult::kFull;
  }
  clear_cluster(made.cluster);
  FatFile above = made;
  above.cluster = folder->cluster == root_ ? 0 : folder->cluster; // the root is told as 0
  write_entry({made.cluster, 0}, entry_of(made, ".          "));
  write_entry({made.cluster, 1}, entry_of(above, "..         "));
  const FatResult result = add(*folder, path, made);
  if (result != FatResult::kDone) {
    free_chain(made.cluster);
  }
  return result;
}

FatResult FatVolume::remove(std::string_view path) {
  if (writable_ == nullptr || !good()) {
    return FatResult::kNoCard;
  }
  const auto file = find(path);
  if (!file) {
    return FatResult::kNotFound;
  }
  if (file->entries == 1 && file->name.empty()) {
    return FatResult::kDenied; // the root
  }
  if ((file->attributes & kReadOnly) != 0) {
    return FatResult::kDenied;
  }
  if (file->folder() && !files_in(file->cluster).empty()) {
    return FatResult::kNotEmpty;
  }
  erase_entries(*file);
  free_chain(file->cluster);
  return FatResult::kDone;
}

FatResult FatVolume::rename(std::string_view path, std::string_view new_path) {
  if (writable_ == nullptr || !good()) {
    return FatResult::kNoCard;
  }
  const auto file = find(path);
  if (!file || file->name.empty()) {
    return FatResult::kNotFound;
  }
  if (const auto other = find(new_path);
      other && (other->place.folder != file->place.folder || other->place.entry != file->place.entry)) {
    return FatResult::kExists;
  }
  const auto folder = parent(new_path);
  if (!folder) {
    return FatResult::kNotFound;
  }
  for (std::uint32_t above = folder->cluster; file->folder();) { // a folder can't go into itself
    if (above == file->cluster) {
      return FatResult::kDenied;
    }
    DiskImage::Sector sector{};
    if (above == root_ || above == 0 || !card_.read(sector_of(above), sector)) {
      break;
    }
    above = (fat32_ ? word(sector, kEntry + 20) << 16 : 0) | word(sector, kEntry + 26);
  }
  FatFile moved = *file;
  const FatResult result = add(*folder, new_path, moved);
  if (result != FatResult::kDone) {
    return result;
  }
  erase_entries(*file);
  if (file->folder() && folder->cluster != file->place.folder) {
    FatFile above = *folder;
    above.cluster = folder->cluster == root_ ? 0 : folder->cluster;
    above.size = 0;
    write_entry({file->cluster, 1}, entry_of(above, "..         "));
  }
  return FatResult::kDone;
}

} // namespace vitrine::devices

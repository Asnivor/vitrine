// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <format>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Sedoric, the Oric's disk system: 256-byte sectors, numbered from 1, with track 20 reserved for its disk settings,
// bitmap and directory. Files point to descriptor sectors, which point to one or more chains of 256-byte data sectors.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256;
constexpr std::size_t kDescriptorEntry = 16;
constexpr std::size_t kMaxWalk = 256;
constexpr std::uint64_t kMapStart = 16;
constexpr std::uint64_t kMapBits = (kSector - kMapStart) * 8;

struct Place {
  std::uint8_t track = 0;
  std::uint8_t sector = 0;

  [[nodiscard]] bool end() const { return track == 0 && sector == 0; }
};

class Sedoric : public FilingSystem {
public:
  explicit Sedoric(std::shared_ptr<const Source> source) : source_(std::move(source)) {}

  [[nodiscard]] bool probe() {
    // a plain image has all of side 0 first; one read from a disk's tracks has the two sides of each track together
    for (std::uint32_t sectors = 16; sectors <= 19; ++sectors) {
      for (const bool together : {false, true}) {
        if (find_geometry(sectors, together) && read_directory()) {
          return true;
        }
      }
    }
    return false;
  }

  [[nodiscard]] std::string name() const override { return "Sedoric"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::string startup_command() const override { return startup_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return std::uint64_t{free_sectors_} * kSector;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return files_; }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    Place descriptor{static_cast<std::uint8_t>((file.more >> 8) & 0xFF), static_cast<std::uint8_t>(file.more & 0xFF)};
    if (descriptor.end()) {
      data.problem = "its descriptor is missing";
      return data;
    }

    std::set<std::uint64_t> seen_descriptors;
    std::set<std::uint64_t> seen_data;
    std::uint32_t wanted = 0;
    bool first_descriptor = true;
    bool have_count = false;

    while (!descriptor.end()) {
      const auto place = place_number(descriptor);
      if (!place) {
        data.problem = "its chain of sectors leads off the disk";
        break;
      }
      if (!seen_descriptors.insert(*place).second) {
        data.problem = "its chain of sectors loops";
        break;
      }
      if (seen_descriptors.size() > kMaxWalk) {
        data.problem = "its chain of sectors loops";
        break;
      }

      const auto sector = source_->bytes(*place, kSector);
      if (sector.size() != kSector) {
        data.problem = "it goes on past the end of the disk";
        break;
      }
      if (!have_count) {
        wanted = le16(sector, 10);
        have_count = true;
      }

      const std::size_t first_pair = first_descriptor ? 12 : 2;
      for (std::size_t at = first_pair; at + 1 < kSector && seen_data.size() < wanted; at += 2) {
        Place data_place{sector[at], sector[at + 1]};
        if (data_place.end()) {
          data.problem = "its descriptor ends before it names every data sector";
          break;
        }
        const auto data_place_number = place_number(data_place);
        if (!data_place_number) {
          data.problem = "its chain of sectors leads off the disk";
          break;
        }
        if (!seen_data.insert(*data_place_number).second) {
          data.problem = "its chain of sectors loops";
          break;
        }

        const std::size_t before = data.bytes.size();
        data.bytes.resize(before + kSector);
        if (!source_->read(*data_place_number, std::span(data.bytes).subspan(before, kSector))) {
          data.bad.push_back({before, kSector});
        }
      }
      if (!data.problem.empty()) {
        break;
      }

      if (seen_data.size() >= wanted) {
        break;
      }
      descriptor = {sector[0], sector[1]};
      first_descriptor = false;
      if (descriptor.end()) {
        data.problem = "its descriptor chain ends before it names every data sector";
      }
    }

    if (data.bytes.size() > file.size) {
      data.bytes.resize(static_cast<std::size_t>(file.size));
    } else if (data.bytes.size() < file.size && data.problem.empty()) {
      data.problem = "its data sectors end before its length";
    }
    return data;
  }

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    constexpr std::size_t kMostBytes = 0xFFFF;
    if (file.bytes.size() > kMostBytes) {
      throw std::runtime_error("it is too large for a file of this machine's");
    }
    const Name name = new_name(file.name, {});
    const std::size_t data_sectors = std::max<std::size_t>(1, (file.bytes.size() + kSector - 1) / kSector);
    const std::size_t descriptors =
        data_sectors <= kFirstPairs ? 1 : 1 + (data_sectors - kFirstPairs + kLaterPairs - 1) / kLaterPairs;

    Map map(*this);
    Slot slot = free_slot(disk, map);
    const std::vector<Place> places = map.take(data_sectors + descriptors);

    // As Sedoric does it, the first descriptor comes before the data.
    const std::span<const Place> data_places = std::span(places).subspan(descriptors);
    std::size_t done = 0;
    for (std::size_t n = 0; n < descriptors; ++n) {
      std::vector<std::uint8_t> sector(kSector);
      if (n + 1 < descriptors) {
        put_place(sector, 0, places[n + 1]);
      }
      if (n == 0) {
        describe(sector, file, data_sectors);
      }
      for (std::size_t at = n == 0 ? kFirstPairsAt : kLaterPairsAt; at < kSector && done < data_sectors; at += 2) {
        put_place(sector, at, data_places[done++]);
      }
      disk.write(*source_, *place_number(places[n]), sector);
    }
    for (std::size_t n = 0; n < data_sectors; ++n) {
      std::vector<std::uint8_t> sector(kSector);
      const auto from = std::span(file.bytes).subspan(std::min(n * kSector, file.bytes.size()));
      std::ranges::copy(from.first(std::min(from.size(), kSector)), sector.begin());
      disk.write(*source_, *place_number(data_places[n]), sector);
    }

    const auto entry = std::span(slot.sector).subspan(slot.at, kDescriptorEntry);
    std::ranges::copy(name, entry.begin());
    put_place(entry, 12, places[0]);
    put_le16(entry, 14, places.size() | kNotProtected << 8U);
    slot.sector[2] = static_cast<std::uint8_t>(slot.at + kDescriptorEntry); // 0 once it is full
    disk.write(*source_, slot.where, slot.sector);
    map.write(disk, 1);
    return name_of(slot.sector, slot.at);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    Map map(*this);
    for (const Place place : sectors_of(file)) {
      map.free(place);
    }

    // The directory has no gaps: its last entry takes the place of the one that goes.
    auto directory = directory_sectors();
    const auto [index, at] = find_entry(directory, file);
    std::size_t last = directory.size() - 1;
    std::size_t end = used_end(directory[last].bytes);
    while (last > index && end == kFirstEntry) {
      end = used_end(directory[--last].bytes);
    }
    const std::size_t from = end - kDescriptorEntry;
    std::copy_n(directory[last].bytes.begin() + static_cast<std::ptrdiff_t>(from), kDescriptorEntry,
                directory[index].bytes.begin() + static_cast<std::ptrdiff_t>(at));
    std::fill_n(directory[last].bytes.begin() + static_cast<std::ptrdiff_t>(from), kDescriptorEntry, std::uint8_t{0});
    directory[last].bytes[2] = static_cast<std::uint8_t>(from);
    if (from == kFirstEntry && last > 0) {
      map.free(directory[last].place);
      put_place(directory[last - 1].bytes, 0, {});
      disk.write(*source_, *place_number(directory[last - 1].place), directory[last - 1].bytes);
      map.directory_grew(-1);
    } else {
      disk.write(*source_, *place_number(directory[last].place), directory[last].bytes);
    }
    if (index != last) {
      disk.write(*source_, *place_number(directory[index].place), directory[index].bytes);
    }
    map.write(disk, -1);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const Name name = new_name(wanted, file.name);
    auto directory = directory_sectors();
    const auto [index, at] = find_entry(directory, file);
    auto& sector = directory[index].bytes;
    std::ranges::copy(name, sector.begin() + static_cast<std::ptrdiff_t>(at));
    disk.write(*source_, *place_number(directory[index].place), sector);
    return name_of(sector, at);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto sectors = source_->size() / kSector;
    BlockUse use(sectors, "sector");

    const auto reserve_place = [&](Place place) {
      const auto number = place_number(place);
      if (number) {
        use.reserve(*number / kSector);
      }
    };
    reserve_place({20, 1});
    reserve_place({20, 2});
    if (std::uint64_t{tracks_per_side_} * sides_ * sectors_per_track_ > kMapBits) { // else some put a file there
      reserve_place({20, 3});
    }

    Place next{20, 4};
    std::set<std::uint64_t> seen_directory;
    while (!next.end()) {
      const auto place = place_number(next);
      if (!place) {
        faults.add({}, "its directory chain leads off the disk");
        break;
      }
      if (!seen_directory.insert(*place).second) {
        faults.add({}, "its directory chain loops");
        break;
      }
      use.reserve(*place / kSector);
      const auto sector = source_->bytes(*place, kSector);
      if (sector.size() != kSector) {
        faults.add({}, "its directory chain goes on past the end of the disk");
        break;
      }
      next = {sector[0], sector[1]};
    }

    for (const auto& file : files_) {
      Place descriptor{static_cast<std::uint8_t>((file.more >> 8) & 0xFF), static_cast<std::uint8_t>(file.more & 0xFF)};
      if (descriptor.end()) {
        faults.add(file.name, "its descriptor is missing");
        continue;
      }

      std::set<std::uint64_t> seen_descriptors;
      std::set<std::uint64_t> seen_data;
      std::uint32_t wanted = 0;
      bool have_count = false;
      bool first_descriptor = true;
      bool damaged = false;

      while (!descriptor.end()) {
        const auto place = place_number(descriptor);
        if (!place) {
          faults.add(file.name, "its chain of sectors leads off the disk");
          damaged = true;
          break;
        }
        if (!seen_descriptors.insert(*place).second) {
          faults.add(file.name, "its chain of sectors loops");
          damaged = true;
          break;
        }
        if (seen_descriptors.size() > kMaxWalk) {
          faults.add(file.name, "its chain of sectors loops");
          damaged = true;
          break;
        }
        (void)use.claim(*place / kSector, file.name);

        const auto sector = source_->bytes(*place, kSector);
        if (sector.size() != kSector) {
          faults.add(file.name, "it goes on past the end of the disk");
          damaged = true;
          break;
        }
        if (!have_count) {
          wanted = le16(sector, 10);
          have_count = true;
        }

        const std::size_t first_pair = first_descriptor ? 12 : 2;
        for (std::size_t at = first_pair; at + 1 < kSector && seen_data.size() < wanted; at += 2) {
          Place data_place{sector[at], sector[at + 1]};
          if (data_place.end()) {
            faults.add(file.name, "its descriptor ends before it names every data sector");
            damaged = true;
            break;
          }
          const auto data_place_number = place_number(data_place);
          if (!data_place_number) {
            faults.add(file.name, "its chain of sectors leads off the disk");
            damaged = true;
            break;
          }
          if (!seen_data.insert(*data_place_number).second) {
            faults.add(file.name, "its chain of sectors loops");
            damaged = true;
            break;
          }
          (void)use.claim(*data_place_number / kSector, file.name);
        }
        if (damaged) {
          break;
        }
        if (seen_data.size() >= wanted) {
          break;
        }
        descriptor = {sector[0], sector[1]};
        first_descriptor = false;
        if (descriptor.end()) {
          faults.add(file.name, "its descriptor chain ends before it names every data sector");
          break;
        }
      }
    }

    use.note_shared(faults, false);
    if (!faults.found().empty()) {
      return;
    }
    // The map says of a sector whether it is free; what no file has may be the system's, which is on every master disk.
    std::uint64_t in_danger = 0;
    for (std::uint64_t sector = 0; sector < sectors; ++sector) {
      in_danger += use.taken(sector) && marked_free(sector) ? 1 : 0;
    }
    if (in_danger != 0) {
      faults.add({}, std::format("{} marked as free but in use by files: the next file saved could overwrite {}",
                                 use.count(in_danger), in_danger == 1 ? "it" : "them"));
    }
  }

private:
  // ---- changing ----
  static constexpr std::size_t kFirstPairsAt = 12; // the data sectors' places in a file's first descriptor,
  static constexpr std::size_t kLaterPairsAt = 2;  // and in the later ones
  static constexpr std::size_t kFirstPairs = (kSector - kFirstPairsAt) / 2;
  static constexpr std::size_t kLaterPairs = (kSector - kLaterPairsAt) / 2;
  static constexpr std::size_t kFirstEntry = 16;
  static constexpr std::size_t kNotProtected = 0x40;
  static constexpr std::uint8_t kDirectoryTrack = 20;

  using Name = std::array<std::uint8_t, 12>; // nine characters and three, with spaces

  struct DirectorySector {
    Place place;
    std::vector<std::uint8_t> bytes;
  };
  struct Slot {
    std::uint64_t where = 0;
    std::vector<std::uint8_t> sector;
    std::size_t at = 0;
  };

  static void put_place(std::span<std::uint8_t> bytes, std::size_t at, Place place) {
    bytes[at] = place.track;
    bytes[at + 1] = place.sector;
  }

  // The map of the free sectors, to be changed and then written. It counts through side 0 and then side 1.
  class Map {
  public:
    explicit Map(const Sedoric& disk)
        : disk_(disk), total_(disk.tracks_per_side_ * disk.sides_ * disk.sectors_per_track_) {
      for (std::uint8_t n = 0; n < (total_ > kMapBits ? 2 : 1); ++n) {
        const auto place = disk_.place_number({kDirectoryTrack, static_cast<std::uint8_t>(2 + n)});
        parts_.push_back(place ? disk_.source_->bytes(*place, kSector) : std::vector<std::uint8_t>{});
        if (parts_.back().size() != kSector) {
          throw std::runtime_error("the disk's map can't be read");
        }
      }
    }
    // The first free ones, or an exception if there are too few.
    [[nodiscard]] std::vector<Place> take(std::size_t count) {
      std::vector<Place> places;
      for (std::uint64_t sector = 0; sector < total_ && places.size() < count; ++sector) {
        const Place place = place_of(sector);
        if (is_free(sector) && disk_.place_number(place)) {
          set(sector, false);
          places.push_back(place);
        }
      }
      if (places.size() < count) {
        throw std::runtime_error("there isn't enough room on the disk");
      }
      return places;
    }
    // One for the directory, which likes to stay on its track.
    [[nodiscard]] Place take_for_directory() {
      constexpr std::uint8_t kStep = 3;
      for (std::uint8_t sector = 4 + kStep; sector <= disk_.sectors_per_track_; sector += kStep) {
        const std::uint64_t number = std::uint64_t{kDirectoryTrack} * disk_.sectors_per_track_ + sector - 1;
        if (is_free(number)) {
          set(number, false);
          return {kDirectoryTrack, sector};
        }
      }
      return take(1).front();
    }
    void free(Place place) {
      const std::uint64_t side = (place.track & 0x80) != 0 ? 1 : 0;
      const std::uint64_t sector =
          (side * disk_.tracks_per_side_ + (place.track & 0x7F)) * disk_.sectors_per_track_ + place.sector - 1;
      if (sector < total_ && !is_free(sector)) {
        set(sector, true);
      }
    }
    void directory_grew(int sectors) { directory_ += sectors; }
    void write(EditSource& disk, int files) {
      auto& head = parts_.front();
      const auto change = [&head](std::size_t at, int by) {
        put_le16(head, at, static_cast<std::size_t>(std::clamp(static_cast<int>(le16(head, at)) + by, 0, 0xFFFF)));
      };
      change(2, free_);
      change(4, files);
      head[8] = static_cast<std::uint8_t>(head[8] + directory_);
      for (std::size_t n = 0; n < parts_.size(); ++n) {
        disk.write(*disk_.source_, *disk_.place_number({kDirectoryTrack, static_cast<std::uint8_t>(2 + n)}), parts_[n]);
      }
    }

  private:
    [[nodiscard]] Place place_of(std::uint64_t sector) const {
      const std::uint64_t track = sector / disk_.sectors_per_track_;
      const bool back = track >= disk_.tracks_per_side_;
      return {static_cast<std::uint8_t>(back ? 0x80 | (track - disk_.tracks_per_side_) : track),
              static_cast<std::uint8_t>(sector % disk_.sectors_per_track_ + 1)};
    }
    [[nodiscard]] std::uint8_t& byte(std::uint64_t sector) {
      return parts_[static_cast<std::size_t>(sector / kMapBits)]
                   [static_cast<std::size_t>(kMapStart + sector % kMapBits / 8)];
    }
    [[nodiscard]] bool is_free(std::uint64_t sector) { return (byte(sector) >> (sector % 8) & 1) != 0; }
    void set(std::uint64_t sector, bool free) {
      const auto bit = static_cast<std::uint8_t>(1U << (sector % 8));
      byte(sector) = static_cast<std::uint8_t>(free ? byte(sector) | bit : byte(sector) & ~bit);
      free_ += free ? 1 : -1;
    }

    const Sedoric& disk_;
    std::uint64_t total_;
    std::vector<std::vector<std::uint8_t>> parts_;
    int free_ = 0;      // how many more there are than before
    int directory_ = 0; // ...of the directory's sectors
  };

  [[nodiscard]] std::vector<DirectorySector> directory_sectors() const {
    std::vector<DirectorySector> sectors;
    std::set<std::uint64_t> seen;
    for (Place next{kDirectoryTrack, 4}; !next.end();) {
      const auto where = place_number(next);
      if (!where || !seen.insert(*where).second) {
        throw std::runtime_error("the disk's directory is damaged");
      }
      sectors.push_back({next, source_->bytes(*where, kSector)});
      const auto& bytes = sectors.back().bytes;
      if (bytes.size() != kSector) {
        throw std::runtime_error("the disk's directory can't be read");
      }
      next = {bytes[0], bytes[1]};
    }
    return sectors;
  }
  // Behind the last entry that is used.
  [[nodiscard]] static std::size_t used_end(std::span<const std::uint8_t> sector) {
    std::size_t end = kSector;
    while (end > kFirstEntry && sector[end - kDescriptorEntry] == 0) {
      end -= kDescriptorEntry;
    }
    return end;
  }
  [[nodiscard]] static std::pair<std::size_t, std::size_t> find_entry(std::span<const DirectorySector> directory,
                                                                      const FileEntry& file) {
    for (std::size_t n = 0; n < directory.size(); ++n) {
      const auto& bytes = directory[n].bytes;
      for (std::size_t at = kFirstEntry; at < kSector; at += kDescriptorEntry) {
        if (bytes[at] != 0 && (std::uint64_t{bytes[at + 12]} << 8U | bytes[at + 13]) == file.more &&
            name_of(bytes, at) == file.name) {
          return {n, at};
        }
      }
    }
    throw std::runtime_error("the disk's directory doesn't have it");
  }
  // A gap in the directory or its end, with a new sector for it if all are full.
  [[nodiscard]] Slot free_slot(EditSource& disk, Map& map) const {
    auto directory = directory_sectors();
    auto& last = directory.back();
    const std::size_t end = used_end(last.bytes);
    if (end < kSector) {
      return {*place_number(last.place), std::move(last.bytes), end};
    }
    const Place place = map.take_for_directory();
    put_place(last.bytes, 0, place);
    disk.write(*source_, *place_number(last.place), last.bytes);
    map.directory_grew(1);
    return {*place_number(place), std::vector<std::uint8_t>(kSector), kFirstEntry};
  }
  // A file's descriptors and data sectors, as far as they can be followed.
  [[nodiscard]] std::vector<Place> sectors_of(const FileEntry& file) const {
    std::vector<Place> places;
    std::set<std::uint64_t> seen;
    Place next{static_cast<std::uint8_t>(file.more >> 8U), static_cast<std::uint8_t>(file.more)};
    std::size_t left = 0;
    for (bool first = true; !next.end(); first = false) {
      const auto where = place_number(next);
      const auto sector = where ? source_->bytes(*where, kSector) : std::vector<std::uint8_t>{};
      if (sector.size() != kSector || !seen.insert(*where).second) {
        break;
      }
      places.push_back(next);
      if (first) {
        left = le16(sector, 10);
      }
      for (std::size_t at = first ? kFirstPairsAt : kLaterPairsAt; at < kSector && left > 0; at += 2, --left) {
        const Place data{sector[at], sector[at + 1]};
        if (place_number(data)) {
          places.push_back(data);
        }
      }
      next = left > 0 ? Place{sector[0], sector[1]} : Place{};
    }
    return places;
  }

  // What a first descriptor says of the file.
  static void describe(std::span<std::uint8_t> sector, const NewFile& file, std::size_t data_sectors) {
    constexpr std::uint8_t kBasic = 0x80;
    constexpr std::uint8_t kCode = 0x40;
    constexpr unsigned kProgramStart = 0x0501;
    unsigned start = kProgramStart;
    unsigned entry = 0;
    const int told = std::sscanf(file.kind.c_str(), "machine code %x AUTO %x", &start, &entry);
    const bool code = told >= 1 || (!file.kind.starts_with("BASIC") && !is_program(file.bytes));
    const bool runs = file.kind.find(" AUTO") != std::string::npos;
    if (code && told < 1) {
      start = file.bytes.size() == kScreen ? kScreenStart : 0;
    }
    sector[2] = 0xFF;
    sector[3] = static_cast<std::uint8_t>((code ? kCode : kBasic) | (runs ? 1 : 0));
    put_le16(sector, 4, start);
    put_le16(sector, 6, start + std::max<std::size_t>(file.bytes.size(), 1) - 1);
    put_le16(sector, 8, !runs || !code ? 0 : told == 2 ? entry : start);
    put_le16(sector, 10, data_sectors);
  }
  static constexpr std::size_t kScreen = 8000; // a picture, which belongs at its own place
  static constexpr unsigned kScreenStart = 0xA000;

  // BASIC's lines from 0501h: each begins with the next one's address, and an address of 0 ends them.
  [[nodiscard]] static bool is_program(std::span<const std::uint8_t> bytes) {
    constexpr std::size_t kStart = 0x0501;
    std::size_t at = 0;
    int lines = 0;
    while (at + 2 <= bytes.size()) {
      const std::size_t next = le16(bytes, at);
      if (next < 0x100) {
        return lines > 0;
      }
      if (next < kStart + at + 5 || next - kStart > bytes.size()) {
        return false;
      }
      at = next - kStart;
      ++lines;
    }
    return false;
  }

  [[nodiscard]] Name new_name(std::string_view wanted, std::string_view but) const {
    const auto dot = wanted.rfind('.');
    std::string stem, extension;
    for (std::size_t i = 0; i < wanted.size(); ++i) {
      const auto c = static_cast<unsigned char>(wanted[i]);
      if (c < 0x80 && std::isalnum(c) != 0) {
        (dot != std::string_view::npos && i > dot ? extension : stem).push_back(static_cast<char>(std::toupper(c)));
      }
    }
    constexpr std::size_t kStem = 9, kExtension = 3;
    if (stem.empty()) {
      throw std::runtime_error("a name here needs a letter or a figure");
    }
    if (extension.empty()) {
      extension = "COM";
    }
    extension.resize(kExtension, ' ');
    const auto make = [&](const std::string& start) {
      Name name;
      name.fill(' ');
      std::ranges::copy(start, name.begin());
      std::ranges::copy(extension, name.begin() + kStem);
      return name;
    };
    stem.resize(std::min(stem.size(), kStem));
    Name name = make(stem);
    for (int n = 2; taken(name, but); ++n) {
      const std::string number = std::to_string(n);
      name = make(stem.substr(0, kStem - number.size()) + number);
    }
    return name;
  }
  [[nodiscard]] bool taken(const Name& name, std::string_view but) const {
    const std::string shown = name_of(name, 0);
    return shown != but && std::ranges::any_of(files_, [&](const FileEntry& file) { return file.name == shown; });
  }

  [[nodiscard]] bool find_geometry(std::uint32_t sectors, bool together) {
    const std::uint64_t directory_track = together ? 40 : 20;
    if (directory_track * sectors + 2 >= source_->size() / kSector) {
      return false;
    }
    const std::uint64_t settings_at = directory_track * sectors * kSector;
    const auto settings = source_->bytes(settings_at, kSector);
    if (settings.size() != kSector) {
      return false;
    }
    const auto bitmap = source_->bytes(settings_at + kSector, kSector);
    if (bitmap.size() != kSector || bitmap[0] != 0xFF || bitmap[1] != 0x00) {
      return false;
    }

    const std::uint32_t tracks = bitmap[6];
    const std::uint32_t listed_sectors = bitmap[7];
    if (listed_sectors != sectors || tracks == 0 || tracks > 100) {
      return false;
    }
    const std::uint32_t sides = (bitmap[9] & 0x80) != 0 ? 2 : 1;
    const std::uint32_t tracks_from_sides = bitmap[9] & 0x7F;
    if (tracks_from_sides != 0 && tracks_from_sides != tracks) {
      return false;
    }
    if (together && sides != 2) {
      return false;
    }
    const std::uint64_t total = std::uint64_t{tracks} * sides * sectors * kSector;
    if (source_->size() < total) {
      return false;
    }

    sectors_per_track_ = sectors;
    together_ = together;
    tracks_per_side_ = tracks;
    sides_ = sides;
    free_sectors_ = le16(bitmap, 2);
    label_ = text(settings, 9, 21);
    startup_ = text(settings, 30, 60);
    return true;
  }

  [[nodiscard]] bool read_directory() {
    files_.clear();
    Place next{20, 4};
    std::set<std::uint64_t> seen;
    for (std::size_t walk = 0; walk < kMaxWalk && !next.end(); ++walk) {
      const auto place = place_number(next);
      if (!place || !seen.insert(*place).second) {
        return false;
      }
      const auto sector = source_->bytes(*place, kSector);
      if (sector.size() != kSector) {
        return false;
      }
      next = {sector[0], sector[1]};
      for (std::size_t at = 16; at + kDescriptorEntry <= kSector; at += kDescriptorEntry) {
        if (sector[at] == 0) {
          continue;
        }
        if (!entry_printable(sector, at)) {
          return false;
        }
        FileEntry file;
        file.name = name_of(sector, at);
        file.attributes = (sector[at + 15] & 0xC0) == 0xC0 ? "protected" : "";
        const std::uint32_t count = sector[at + 14] | (static_cast<std::uint32_t>(sector[at + 15] & 0x3F) << 8);
        const Place descriptor{sector[at + 12], sector[at + 13]};
        const auto descriptor_place = place_number(descriptor);
        if (descriptor_place) {
          const auto descriptor_sector = source_->bytes(*descriptor_place, kSector);
          if (descriptor_sector.size() == kSector) {
            const std::uint32_t start = le16(descriptor_sector, 4);
            const std::uint32_t last = le16(descriptor_sector, 6);
            file.size = last >= start ? std::uint64_t{last - start} + 1 : 0;
            const std::uint8_t kind = descriptor_sector[3];
            file.kind = (kind & 0x80) != 0   ? "BASIC"
                        : (kind & 0x40) != 0 ? std::format("machine code {:04X}", start)
                        : (kind & 0x20) != 0 ? "array"
                                             : "data";
            if ((kind & 0xC0) != 0 && (kind & 1) != 0) {
              file.kind += " AUTO"; // it runs when it is loaded
              const std::uint32_t entry = le16(descriptor_sector, 8);
              if ((kind & 0x80) == 0 && entry != start) {
                file.kind += std::format(" {:04X}", entry);
              }
            }
          }
        }
        if (file.size == 0 && count != 0) {
          file.size = std::uint64_t{count} * kSector;
        }
        file.where = descriptor_place.value_or(0);
        file.more = descriptor.track << 8 | descriptor.sector;
        files_.push_back(std::move(file));
      }
    }
    return true;
  }

  [[nodiscard]] bool entry_printable(std::span<const std::uint8_t> sector, std::size_t at) const {
    for (std::size_t i = at; i < at + 9; ++i) {
      if (sector[i] < 0x20 || sector[i] > 0x7E) {
        return false;
      }
    }
    for (std::size_t i = at + 9; i < at + 12; ++i) {
      if (sector[i] != 0 && (sector[i] < 0x20 || sector[i] > 0x7E)) {
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] static std::string name_of(std::span<const std::uint8_t> sector, std::size_t at) {
    std::string name;
    for (std::size_t i = at; i < at + 9; ++i) {
      if (sector[i] != 0 && sector[i] != ' ') {
        name.push_back(static_cast<char>(sector[i]));
      }
    }
    std::string extension;
    for (std::size_t i = at + 9; i < at + 12; ++i) {
      if (sector[i] != 0 && sector[i] != ' ') {
        extension.push_back(static_cast<char>(sector[i]));
      }
    }
    if (!extension.empty()) {
      name.push_back('.');
      name += extension;
    }
    return name;
  }

  [[nodiscard]] std::string text(std::span<const std::uint8_t> sector, std::size_t at, std::size_t length) const {
    std::string out;
    for (std::size_t i = at; i < at + length && i < sector.size(); ++i) {
      const std::uint8_t c = sector[i];
      if (c >= 0x20 && c <= 0x7E) {
        out.push_back(static_cast<char>(c));
      } else if (c == 0) {
        break;
      } else {
        out.clear();
        break;
      }
    }
    const auto end = out.find_last_not_of(' ');
    if (end == std::string::npos) {
      out.clear();
    } else {
      out.erase(end + 1);
    }
    return out;
  }

  [[nodiscard]] std::optional<std::uint64_t> place_number(Place place) const {
    const std::uint32_t track = place.track & 0x7F;
    const std::uint32_t side = (place.track & 0x80) != 0 ? 1 : 0;
    if (place.sector == 0 || place.sector > sectors_per_track_ || side >= sides_ || track >= tracks_per_side_) {
      return std::nullopt;
    }
    const std::uint64_t sector_number =
        (together_ ? std::uint64_t{track} * 2 + side : std::uint64_t{side} * tracks_per_side_ + track) *
            sectors_per_track_ +
        (std::uint64_t{place.sector} - 1);
    const std::uint64_t offset = sector_number * kSector;
    return offset + kSector <= source_->size() ? std::optional<std::uint64_t>{offset} : std::nullopt;
  }

  // Whether the map in track 20's sectors 2 and 3 has a sector as free. It counts through side 0 and then side 1.
  [[nodiscard]] bool marked_free(std::uint64_t sector) const {
    const std::uint64_t track = sector / sectors_per_track_;
    const std::uint64_t in_map =
        together_ ? ((track & 1) * tracks_per_side_ + track / 2) * sectors_per_track_ + sector % sectors_per_track_
                  : sector;
    const auto place = place_number({20, static_cast<std::uint8_t>(in_map < kMapBits ? 2 : 3)});
    if (!place || in_map >= 2 * kMapBits) {
      return false;
    }
    const std::uint64_t bit = in_map % kMapBits;
    const auto map = source_->bytes(*place, kSector);
    return map.size() == kSector && (map[static_cast<std::size_t>(kMapStart + bit / 8)] >> (bit % 8) & 1) != 0;
  }

  std::shared_ptr<const Source> source_;
  std::uint32_t sectors_per_track_ = 0;
  std::uint32_t tracks_per_side_ = 0;
  std::uint32_t sides_ = 0;
  bool together_ = false;
  std::uint32_t free_sectors_ = 0;
  std::string label_;
  std::string startup_;
  std::vector<FileEntry> files_;
};

} // namespace

std::unique_ptr<FilingSystem> open_sedoric(std::shared_ptr<const Source> source) {
  if (source->size() < 21 * 16 * kSector) {
    return nullptr;
  }
  auto files = std::make_unique<Sedoric>(std::move(source));
  return files->probe() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

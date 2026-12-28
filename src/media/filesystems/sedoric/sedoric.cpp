// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>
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
            if ((kind & 0x80) != 0) {
              file.kind = "BASIC";
            } else if ((kind & 0x40) != 0) {
              file.kind = "machine code";
            } else if ((kind & 0x20) != 0) {
              file.kind = "array";
            } else {
              file.kind = "data";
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

  [[nodiscard]] std::string name_of(std::span<const std::uint8_t> sector, std::size_t at) const {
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

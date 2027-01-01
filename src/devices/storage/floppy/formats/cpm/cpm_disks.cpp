// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

#include "devices/storage/floppy/formats/copyqm/copyqm.h"
#include "devices/storage/floppy/formats/imd/imd.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kErased = 0xE5;
constexpr std::size_t kEntryBytes = 32;
constexpr std::size_t kRecordBytes = 128;
constexpr int kSpareCylinders = 5; // fewer than this many past a disk's last may be recorded too

// The order in which the sectors of a freshly formatted disk pass the head, as the machines' own system disks have it.
constexpr std::array<std::uint8_t, 10> kKayproOrder = {0, 8, 3, 6, 1, 9, 4, 7, 2, 5};
constexpr std::array<std::uint8_t, 10> kQx10Order = {0, 7, 4, 1, 8, 5, 2, 9, 6, 3};
constexpr std::array<std::uint8_t, 16> kQx10BootOrder = {0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15};
// The Tiki 100's as MAME's tiki100_dsk.cpp has it, from a dump of each.
constexpr std::array<std::uint8_t, 10> kTikiOrder = {0, 5, 1, 6, 2, 7, 3, 8, 4, 9};
constexpr std::array<std::uint8_t, 18> kTikiSingleOrder = {0, 9, 5, 14, 10, 1, 15, 6, 2, 11, 7, 16, 12, 3, 17, 8, 4, 13};
// The Bondwells' own system disks: the 2 has the 12's.
constexpr std::array<std::uint8_t, 18> kBondwell12Order = {0, 9, 1, 10, 2, 11, 3, 12, 4, 13, 5, 14, 6, 15, 7, 16, 8, 17};
constexpr std::array<std::uint8_t, 18> kBondwell14Order = {0, 6, 12, 1, 7, 13, 2, 8, 14, 3, 9, 15, 4, 10, 16, 5, 11, 17};

constexpr auto kFormats = std::to_array<CpmDiskFormat>({
    {.id = "osborne-dd",
     .name = "Osborne, double density",
     .machines = "osborne",
     .sectors = 5,
     .sector_size = 1024,
     .reserved_tracks = 3},
    {.id = "osborne-sd",
     .name = "Osborne, single density",
     .machines = "osborne",
     .sectors = 10,
     .sector_size = 256,
     .fm = true,
     .reserved_tracks = 3,
     .skew = 2,
     .block = 2048,
     .directory_blocks = 1},
    {.id = "kaypro-4",
     .name = "Kaypro 4 and 10, two sides",
     .machines = "kaypro",
     .sides = 2,
     .first_sector = 0,
     .second_side_first = 10,
     .second_side_head_0 = true,
     .order = kKayproOrder,
     .block = 2048},
    {.id = "kaypro-2",
     .name = "Kaypro II, one side",
     .machines = "kaypro",
     .first_sector = 0,
     .order = kKayproOrder,
     .directory_blocks = 4},
    {.id = "qx10",
     .name = "Epson QX-10",
     .machines = "qx10",
     .sides = 2,
     .order = kQx10Order,
     .boot_cylinders = 2,
     .boot_sectors = 16,
     .boot_sector_size = 256,
     .reserved_tracks = 4,
     .block = 2048,
     .entries = 128},
    // z88dk's QX-10 disks keep 64 directory entries (issue 665).
    {.id = "qx10-z88dk",
     .name = "Epson QX-10, z88dk",
     .machines = "qx10",
     .sides = 2,
     .order = kQx10Order,
     .boot_cylinders = 2,
     .boot_sectors = 16,
     .boot_sector_size = 256,
     .reserved_tracks = 4,
     .block = 2048,
     .directory_blocks = 1,
     .entries = 64},
    {.id = "qx16",
     .name = "Epson QX-16",
     .machines = "qx10",
     .cylinders = 80,
     .sides = 2,
     .order = kQx10Order,
     .boot_cylinders = 1,
     .boot_sides = 1,
     .boot_sectors = 16,
     .boot_sector_size = 256,
     .reserved_tracks = 4,
     .block = 2048,
     .directory_blocks = 6,
     .entries = 384,
     .tpm_dates = true},
    {.id = "tiki-400k",
     .name = "Tiki 100, 400K",
     .machines = "tiki100",
     .sides = 2,
     .order = kTikiOrder,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "tiki-200k", .name = "Tiki 100, 200K", .machines = "tiki100", .order = kTikiOrder, .reserved_tracks = 2},
    // Two more of 400K after the Tiki's: the Vixen's is the same but for its sectors' size, which an image doesn't
    // tell.
    {.id = "zorba",
     .name = "Zorba",
     .machines = "zorba",
     .sides = 2,
     .second_side_first = 11,
     .second_side_head_0 = true,
     .reserved_tracks = 2,
     .block = 2048,
     .directory_blocks = 1},
    {.id = "osborne-vixen",
     .name = "Osborne Vixen",
     .machines = "osborne",
     .sides = 2,
     .sectors = 5,
     .sector_size = 1024,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "tiki-800k",
     .name = "Tiki 100, 800K",
     .machines = "tiki100",
     .cylinders = 80,
     .sides = 2,
     .order = kTikiOrder,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "tiki-90k",
     .name = "Tiki 100, single density",
     .machines = "tiki100",
     .sectors = 18,
     .sector_size = 128,
     .fm = true,
     .order = kTikiSingleOrder,
     .reserved_tracks = 3,
     .skew = 5,
     .directory_blocks = 1,
     .entries = 32},
    {.id = "rm380z-sd",
     .name = "Research Machines 380Z, single density",
     .machines = "rm380z",
     .sectors = 16,
     .sector_size = 128,
     .fm = true,
     .reserved_tracks = 3,
     .skew = 3},
    {.id = "alphatronic",
     .name = "alphaTronic PC",
     .machines = "alphatronic",
     .sides = 2,
     .sectors = 16,
     .sector_size = 256,
     .reserved_tracks = 4,
     .block = 2048,
     .entries = 128},
    {.id = "iq151",
     .name = "IQ 151",
     .machines = "iq151",
     .cylinders = 77,
     .sectors = 26,
     .sector_size = 128,
     .fm = true,
     .reserved_tracks = 2,
     .skew = 6},
    {.id = "robotron-800",
     .name = "Robotron, 800K",
     .machines = "a5105",
     .cylinders = 80,
     .sides = 2,
     .sectors = 5,
     .sector_size = 1024,
     .reserved_tracks = 4,
     .block = 2048,
     .entries = 128},
    {.id = "xerox-820",
     .name = "Xerox 820, 5.25-inch",
     .machines = "xerox820",
     .sectors = 18,
     .sector_size = 128,
     .fm = true,
     .reserved_tracks = 3,
     .skew = 5,
     .directory_blocks = 1,
     .entries = 32},
    {.id = "ibm-3740",
     .name = "8-inch, single density",
     .machines = "xerox820",
     .cylinders = 77,
     .sectors = 26,
     .sector_size = 128,
     .fm = true,
     .eight_inch = true,
     .reserved_tracks = 2,
     .skew = 6},
    {.id = "juku",
     .name = "Juku",
     .machines = "juku",
     .cylinders = 80,
     .sides = 2,
     .reserved_tracks = 2,
     .skew = 2,
     .side_0_first = true,
     .block = 4096,
     .directory_blocks = 1,
     .entries = 128},
    {.id = "bondwell-12",
     .name = "Bondwell 12, one side",
     .machines = "bondwell",
     .sectors = 18,
     .sector_size = 256,
     .first_sector = 0,
     .order = kBondwell12Order,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "bondwell-14",
     .name = "Bondwell 14, two sides",
     .machines = "bondwell",
     .sides = 2,
     .sectors = 18,
     .sector_size = 256,
     .first_sector = 0,
     .order = kBondwell14Order,
     .reserved_tracks = 4,
     .block = 2048,
     .entries = 128},
    {.id = "attache",
     .name = "Otrona Attache",
     .machines = "attache",
     .sides = 2,
     .order = kTikiOrder,
     .reserved_tracks = 3,
     .side_0_first = true,
     .block = 2048,
     .entries = 128},
    {.id = "rc702-40",
     .name = "RC702 Piccolo, 40 tracks",
     .machines = "rc702",
     .cylinders = 40,
     .sides = 2,
     .sectors = 9,
     .boot_cylinders = 1,
     .boot_sectors = 16,
     .boot_sector_size = 128,
     .boot_fm = true,
     .reserved_tracks = 4,
     .skew = 2,
     .block = 2048,
     .entries = 128},
    {.id = "rc702",
     .name = "RC702 Piccolo",
     .machines = "rc702",
     .cylinders = 36,
     .sides = 2,
     .sectors = 9,
     .boot_cylinders = 1,
     .boot_sectors = 16,
     .boot_sector_size = 128,
     .boot_fm = true,
     .reserved_tracks = 4,
     .skew = 2,
     .block = 2048,
     .entries = 128},
    {.id = "rc703",
     .name = "RC703 Piccolo",
     .machines = "rc703",
     .cylinders = 80,
     .sides = 2,
     .reserved_tracks = 4,
     .skew = 2,
     .block = 2048,
     .entries = 128},
    {.id = "rc702maxi",
     .name = "RC702 Piccolo, 8-inch",
     .machines = "rc702maxi",
     .cylinders = 77,
     .sides = 2,
     .sectors = 15,
     .eight_inch = true,
     .boot_cylinders = 1,
     .boot_sectors = 26,
     .boot_sector_size = 128,
     .boot_fm = true,
     .reserved_tracks = 4,
     .skew = 4,
     .block = 2048,
     .entries = 128},
    {.id = "p2000c",
     .name = "Philips P2000C, 640K",
     .machines = "p2000c",
     .cylinders = 80,
     .sides = 2,
     .sectors = 16,
     .sector_size = 256,
     .reserved_tracks = 2,
     .block = 4096,
     .directory_blocks = 1,
     .entries = 128},
    {.id = "v1050",
     .name = "Visual 1050",
     .machines = "v1050",
     .cylinders = 80,
     .order = kQx10Order,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "v1050-ds",
     .name = "Visual 1050, two sides",
     .machines = "v1050",
     .cylinders = 80,
     .sides = 2,
     .order = kQx10Order,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "nascom-ss",
     .name = "Nascom, one side",
     .machines = "nascom",
     .cylinders = 77,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "nascom-ds",
     .name = "Nascom, two sides",
     .machines = "nascom",
     .cylinders = 77,
     .sides = 2,
     .reserved_tracks = 2,
     .side_0_first = true,
     .block = 2048,
     .entries = 128},
    // Two sides have other sector numbers than one, by which the BIOS tells them apart.
    {.id = "ampro",
     .name = "Ampro, 400K",
     .machines = "ampro",
     .sides = 2,
     .first_sector = 17,
     .order = kTikiOrder,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "ampro-200k",
     .name = "Ampro, one side",
     .machines = "ampro",
     .order = kTikiOrder,
     .reserved_tracks = 2,
     .block = 2048,
     .directory_blocks = 1},
    {.id = "ampro-800k",
     .name = "Ampro, 80 tracks",
     .machines = "ampro",
     .cylinders = 80,
     .sides = 2,
     .sectors = 5,
     .sector_size = 1024,
     .first_sector = 17,
     .reserved_tracks = 2,
     .block = 2048,
     .directory_blocks = 4,
     .entries = 256},
    {.id = "idpartner",
     .name = "Iskra Delta Partner",
     .machines = "idpartner",
     .cylinders = 73,
     .sides = 2,
     .sectors = 18,
     .sector_size = 256,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    {.id = "bondwell-2",
     .name = "Bondwell 2",
     .machines = "bondwell2",
     .cylinders = 80,
     .sectors = 18,
     .sector_size = 256,
     .first_sector = 0,
     .order = kBondwell12Order,
     .reserved_tracks = 2,
     .block = 2048,
     .entries = 128},
    // Sectors 1 to 5, but the first track's last is number 9: its ROM starts no other disk.
    {.id = "profi",
     .name = "Profi, 800K",
     .machines = "profi",
     .cylinders = 80,
     .sides = 2,
     .sectors = 5,
     .sector_size = 1024,
     .boot_mark = 9,
     .reserved_tracks = 0,
     .block = 2048,
     .entries = 128,
     .wide = true},
    // ICE Felix's HC computers, from George Chirtoaca's description of them: BASIC's disks and CP/M's.
    {.id = "hc-basic",
     .name = "HC BASIC, 640K",
     .machines = "hc",
     .cylinders = 80,
     .sides = 2,
     .sectors = 16,
     .sector_size = 256,
     .reserved_tracks = 0,
     .skew = 2,
     .block = 2048,
     .entries = 128,
     .wide = true,
     .hc_basic = true},
    {.id = "hc-basic-320k",
     .name = "HC BASIC, 320K",
     .machines = "hc",
     .sides = 2,
     .sectors = 16,
     .sector_size = 256,
     .reserved_tracks = 0,
     .skew = 2,
     .block = 2048,
     .entries = 128,
     .wide = true,
     .hc_basic = true},
    {.id = "hc-cpm",
     .name = "HC and CoBra, 720K",
     .machines = "hc cobra",
     .cylinders = 80,
     .sides = 2,
     .sectors = 9,
     .reserved_tracks = 4,
     .skew = 2,
     .block = 2048,
     .entries = 128},
    {.id = "hc-cpm-360k",
     .name = "HC, 360K",
     .machines = "hc",
     .sides = 2,
     .sectors = 9,
     .reserved_tracks = 2,
     .skew = 2,
     .block = 2048,
     .directory_blocks = 1},
});

// One track's shape.
struct TrackShape {
  int sectors, sector_size, first_sector;
  std::uint8_t head;
  std::span<const std::uint8_t> order;
  bool fm;
  int last_sector;

  // The number of a sector that is the `place`th of the image's, and back.
  [[nodiscard]] int number_at(int place) const {
    return last_sector >= 0 && place == sectors - 1 ? last_sector : first_sector + place;
  }
  [[nodiscard]] int place_of(int number) const {
    return last_sector >= 0 && number == last_sector ? sectors - 1 : number - first_sector;
  }
};

TrackShape shape_of(const CpmDiskFormat& f, int cylinder, int side) {
  TrackShape shape{f.sectors, f.sector_size, f.first_sector, static_cast<std::uint8_t>(side), f.order, f.fm,
                   cylinder == 0 && side == 0 ? f.boot_mark : -1};
  if (side == 1 && f.second_side_first >= 0) {
    shape.first_sector = f.second_side_first;
  }
  if (side == 1 && f.second_side_head_0) {
    shape.head = 0;
  }
  if (cylinder < f.boot_cylinders && side < f.boot_sides) {
    shape.sectors = f.boot_sectors;
    shape.sector_size = f.boot_sector_size;
    shape.order = kQx10BootOrder;
    if (f.boot_fm) {
      shape.fm = side == 0;
      shape.sector_size <<= side;
      shape.order = {};
    }
  }
  return shape;
}

std::uint8_t size_code(int bytes) {
  std::uint8_t code = 0;
  while ((128 << code) < bytes) {
    ++code;
  }
  return code;
}

std::vector<DecodedSector> sectors_on(const MfmTrack& track, bool fm) {
  WeakBitRng rng(1);
  if (!fm) {
    return mfm_format::decode_sectors(track, rng);
  }
  std::vector<DecodedSector> out;
  for (auto& found : fm_format::decode_sector_locations(track, rng)) {
    out.push_back(std::move(found.sector));
  }
  return out;
}

std::string extension_of(std::string_view name) {
  std::string extension;
  if (const auto dot = name.rfind('.'); dot != std::string_view::npos) {
    for (const char c : name.substr(dot + 1)) {
      extension += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
  }
  return extension;
}

// Of two lists of machines, between spaces.
bool has_common_word(std::string_view first, std::string_view second) {
  const std::string among = " " + std::string(second) + " ";
  while (!first.empty()) {
    const auto word = first.substr(0, first.find(' '));
    if (!word.empty() && among.find(" " + std::string(word) + " ") != std::string::npos) {
      return true;
    }
    first.remove_prefix(std::min(word.size() + 1, first.size()));
  }
  return false;
}

bool is_name_byte(std::uint8_t value) {
  const auto letter = static_cast<std::uint8_t>(value & 0x7F); // the top bits are the file's attributes
  return letter >= 0x20 && letter < 0x7F;
}

} // namespace

std::size_t CpmDiskFormat::boot_bytes() const {
  // in single density, the second side has twice as much
  const int tracks = boot_fm ? boot_cylinders * sides * (sides + 1) / 2 : boot_tracks();
  return static_cast<std::size_t>(tracks) * static_cast<std::size_t>(boot_sectors) *
         static_cast<std::size_t>(boot_sector_size);
}

std::size_t CpmDiskFormat::data_bytes() const {
  return static_cast<std::size_t>(cylinders * sides - boot_tracks()) * track_bytes();
}

std::span<const CpmDiskFormat> cpm_disk_formats() { return kFormats; }

const CpmDiskFormat& cpm_disk_format(std::string_view id) {
  const auto found = std::ranges::find(kFormats, id, &CpmDiskFormat::id);
  if (found == kFormats.end()) {
    throw std::out_of_range("no CP/M disk format called " + std::string(id));
  }
  return *found;
}

FluxDisk flux_from_cpm_sectors(std::span<const std::uint8_t> image, const CpmDiskFormat& format) {
  if (image.size() > format.image_bytes()) {
    throw DiskFormatError("the image has " + std::to_string(image.size()) + " bytes, and a disk of the format \"" +
                          std::string(format.name) + "\" holds " + std::to_string(format.image_bytes()));
  }
  FluxDisk disk;
  std::size_t at = 0;
  for (int cylinder = 0; cylinder < format.cylinders; ++cylinder) {
    for (int side = 0; side < format.sides; ++side) {
      const auto shape = shape_of(format, cylinder, side);
      const auto bytes = static_cast<std::size_t>(shape.sector_size);
      std::vector<TrackSector> sectors;
      for (int position = 0; position < shape.sectors; ++position) {
        const int number =
            shape.order.empty() ? position : static_cast<int>(shape.order[static_cast<std::size_t>(position)]);
        TrackSector sector;
        sector.c = static_cast<std::uint8_t>(cylinder);
        sector.h = shape.head;
        sector.r = static_cast<std::uint8_t>(shape.number_at(number));
        sector.n = size_code(shape.sector_size);
        sector.data.assign(bytes, kErased);
        const std::size_t from = at + static_cast<std::size_t>(number) * bytes;
        if (from < image.size()) {
          const auto count = std::min(bytes, image.size() - from);
          std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(from), count, sector.data.begin());
        }
        sectors.push_back(std::move(sector));
      }
      disk.set_track(cylinder, side, build_fitting_track(sectors, shape.fm, format.eight_inch));
      at += static_cast<std::size_t>(shape.sectors) * bytes;
    }
  }
  return disk;
}

std::optional<std::vector<std::uint8_t>> cpm_sectors_from_flux(const FluxDisk& disk, const CpmDiskFormat& format,
                                                              bool damaged) {
  int good = 0;
  int wanted = 0;
  std::vector<std::uint8_t> image;
  image.reserve(format.image_bytes());
  for (int cylinder = 0; cylinder < format.cylinders; ++cylinder) {
    for (int side = 0; side < format.sides; ++side) {
      const auto shape = shape_of(format, cylinder, side);
      const auto bytes = static_cast<std::size_t>(shape.sector_size);
      const auto start = image.size();
      image.resize(start + static_cast<std::size_t>(shape.sectors) * bytes, kErased);
      const auto track = disk.track(cylinder, side);
      wanted += shape.sectors;
      if (track == nullptr) {
        if (!damaged) {
          return std::nullopt;
        }
        continue;
      }
      int found = 0;
      for (const auto& sector : sectors_on(*track, shape.fm)) {
        const int number = shape.place_of(sector.r);
        if (number < 0 || number >= shape.sectors || sector.size_bytes() != shape.sector_size || !sector.has_data ||
            !sector.id_crc_ok || !sector.data_crc_ok || sector.data.size() < bytes) {
          continue;
        }
        std::copy_n(sector.data.begin(), bytes,
                    image.begin() + static_cast<std::ptrdiff_t>(start + static_cast<std::size_t>(number) * bytes));
        ++found;
      }
      if (found < shape.sectors && !damaged) {
        return std::nullopt;
      }
      good += found;
    }
  }
  return good * 2 > wanted ? std::optional(std::move(image)) : std::nullopt;
}

std::size_t cpm_data_start(const CpmDiskFormat& format) {
  // the reserved tracks that aren't boot tracks of another shape
  const auto reserved = static_cast<std::size_t>(format.reserved_tracks - format.boot_tracks());
  return format.boot_bytes() + reserved * format.track_bytes();
}

std::vector<std::size_t> cpm_sector_order(const CpmDiskFormat& format) {
  // each logical sector is `skew` further round, on to the next free one
  std::vector<std::size_t> physical;
  const auto count = static_cast<std::size_t>(format.sectors);
  std::size_t next = 0;
  while (physical.size() < count) {
    while (std::ranges::find(physical, next) != physical.end()) {
      next = (next + 1) % count;
    }
    physical.push_back(next);
    next = (next + static_cast<std::size_t>(format.skew)) % count;
  }
  return physical;
}

std::size_t cpm_sector_place(const CpmDiskFormat& format, std::span<const std::size_t> order, std::size_t sector) {
  const auto bytes = static_cast<std::size_t>(format.sector_size);
  const std::size_t track = sector / order.size();
  const std::size_t on_track = order[sector % order.size()] * bytes;
  if (!format.side_0_first) {
    return cpm_data_start(format) + track * format.track_bytes() + on_track;
  }
  const auto cylinders = static_cast<std::size_t>(format.cylinders);
  const std::size_t of_disk = track + static_cast<std::size_t>(format.reserved_tracks);
  const std::size_t in_image = of_disk % cylinders * static_cast<std::size_t>(format.sides) + of_disk / cylinders;
  return in_image * format.track_bytes() + on_track;
}

std::vector<std::uint8_t> cpm_data_area(std::span<const std::uint8_t> image, const CpmDiskFormat& format) {
  const std::size_t start = cpm_data_start(format);
  if (image.size() <= start) {
    return {};
  }
  const auto order = cpm_sector_order(format);
  const auto bytes = static_cast<std::size_t>(format.sector_size);
  std::vector<std::uint8_t> out(image.size() - start, kErased);
  for (std::size_t sector = 0; sector * bytes < out.size(); ++sector) {
    const std::size_t from = cpm_sector_place(format, order, sector);
    if (from < image.size()) {
      std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(from),
                  std::min({bytes, image.size() - from, out.size() - sector * bytes}),
                  out.begin() + static_cast<std::ptrdiff_t>(sector * bytes));
    }
  }
  return out;
}

bool is_cpm_directory(std::span<const std::uint8_t> data_area, const CpmDiskFormat& format) {
  const auto blocks = format.data_bytes() / format.block;
  const bool wide = format.wide || blocks > 256;
  // an entry has room for this many times 16K; its extent number counts them in its low bits
  const std::size_t extents = std::max<std::size_t>((wide ? 8 : 16) * std::size_t{format.block} / 16384, 1);
  int files = 0;
  int odd = 0; // with another number of blocks than their length needs: another format's blocks
  for (std::size_t n = 0; n < format.entries; ++n) {
    const std::size_t at = n * kEntryBytes;
    if (at + kEntryBytes > data_area.size()) {
      return false;
    }
    const auto entry = data_area.subspan(at, kEntryBytes);
    if (entry[0] == kErased) {
      continue;
    }
    if (format.tpm_dates && entry[0] == 0xE1) {
      continue;
    }
    // a user number, or CP/M Plus's label, date stamps and passwords
    if (entry[0] > 0x21) {
      return false;
    }
    if (entry[0] >= 0x10) {
      continue;
    }
    if (!std::all_of(entry.begin() + 1, entry.begin() + 12, is_name_byte) || entry[15] > 0x80) {
      return false;
    }
    std::size_t used = 0;
    for (std::size_t i = 16; i < kEntryBytes; i += wide ? 2 : 1) {
      const std::size_t block = entry[i] + (wide ? std::size_t{entry[i + 1]} * 256 : 0);
      if (block >= blocks) {
        return false;
      }
      used += block != 0 ? 1 : 0;
    }
    const std::size_t bytes = ((entry[12] % extents) * 128 + entry[15]) * kRecordBytes;
    odd += used != (bytes + format.block - 1) / format.block ? 1 : 0;
    ++files;
  }
  return files > 0 && odd * 2 <= files;
}

std::optional<CpmDisk> read_cpm_disk(const FluxDisk& disk) {
  // First a format that every track fits, for another's directory may look right in most of its sectors
  for (const bool damaged : {false, true}) {
    for (const auto& format : kFormats) {
      const bool same_size = disk.sides() == format.sides && disk.cylinders() < format.cylinders + kSpareCylinders;
      if (damaged ? disk.sides() < format.sides : !same_size) {
        continue;
      }
      const auto image = cpm_sectors_from_flux(disk, format, damaged);
      if (!image) {
        continue;
      }
      auto data = cpm_data_area(*image, format);
      if (is_cpm_directory(data, format)) {
        return CpmDisk{&format, std::move(data)};
      }
    }
  }
  return std::nullopt;
}

std::optional<WrittenDisk> write_cpm_disk(const FluxDisk& disk, std::string_view name, std::string_view machine,
                                          std::string_view extensions) {
  const std::string extension = extension_of(name);
  const std::string words = " " + std::string(extensions) + " ";
  const bool own = !extension.empty() && words.find(" " + extension + " ") != std::string::npos;
  const std::string plain(extensions.substr(0, extensions.find(' ')));
  bool single_density = false;
  for (const auto& format : kFormats) {
    if (!has_common_word(format.machines, machine)) {
      continue;
    }
    auto image = cpm_sectors_from_flux(disk, format);
    if (!image || !holds_the_disk(flux_from_cpm_sectors(*image, format), disk)) {
      continue;
    }
    if (own) {
      return WrittenDisk{std::move(*image), extension, false, {}};
    }
    single_density = format.fm;
    if (format.fm || (extension != "dsk" && extension != "d88")) {
      return WrittenDisk{std::move(*image), plain, true, "saved as a plain image of its sectors"};
    }
  }
  if (!own && !single_density) {
    WeakBitRng rng(1);
    for (int cylinder = 0; cylinder < disk.cylinders() && !single_density; ++cylinder) {
      const auto track = disk.track(cylinder, 0);
      single_density = track != nullptr && !fm_format::decode_sectors(*track, rng).empty();
    }
    if (!single_density) {
      return write_disk_image(disk, name, "dsk");
    }
  }
  // neither kind of image holds it unless it is an Extended DSK, which has double density only
  return checked_disk(disk, {}, plain, [](auto data) -> FluxDisk {
    throw DiskFormatError("no plain image of " + std::to_string(data.size()) + " bytes holds this disk");
  });
}

const CpmDiskFormat* identify_cpm_sectors(std::span<const std::uint8_t> image, std::string_view machines) {
  // whole, or cut after the last block in use, which a disk written by a tool often is
  for (const bool cut : {false, true}) {
    for (const auto& format : kFormats) {
      if (!machines.empty() && !has_common_word(format.machines, machines)) {
        continue;
      }
      const bool fits = cut ? image.size() < format.image_bytes() && image.size() % 1024 == 0
                            : image.size() == format.image_bytes();
      if (fits && is_cpm_directory(cpm_data_area(image, format), format)) {
        return &format;
      }
    }
  }
  return nullptr;
}

std::size_t cpm_file_room(const CpmDiskFormat& format) {
  const std::size_t reserved = cpm_data_start(format) - format.boot_bytes();
  return ((format.data_bytes() - reserved) / format.block - format.directory_blocks) * format.block;
}

FluxDisk cpm_disk_with_file(const CpmDiskFormat& format, std::string_view file_name,
                            std::span<const std::uint8_t> file) {
  const std::size_t block = format.block;
  const std::size_t blocks = format.data_bytes() / block;
  const bool wide = format.wide || blocks > 256;
  const std::size_t reserved = cpm_data_start(format) - format.boot_bytes();
  const std::size_t needed = (file.size() + block - 1) / block;
  if (file.size() > cpm_file_room(format)) {
    throw DiskFormatError("the program is too long for one disk of the machine");
  }
  std::vector<std::uint8_t> data(format.data_bytes() - reserved, kErased);

  // the name in capitals, eight letters and three
  std::array<std::uint8_t, 11> name{};
  name.fill(' ');
  const auto slash = file_name.find_last_of("/\\");
  auto stem = slash == std::string_view::npos ? file_name : file_name.substr(slash + 1);
  std::string_view extension = "COM";
  if (const auto dot = stem.rfind('.'); dot != std::string_view::npos) {
    extension = stem.substr(dot + 1);
    stem = stem.substr(0, dot);
  }
  const auto put = [&](std::string_view text, std::size_t from, std::size_t longest) {
    std::size_t count = 0;
    for (const char c : text) {
      const bool small = c >= 'a' && c <= 'z';
      if (count < longest && (small || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
        name[from + count] = static_cast<std::uint8_t>(small ? c - 'a' + 'A' : c);
        ++count;
      } else if (c == '(' || c == '[') {
        break; // the tags of an archive's name
      }
    }
    return count;
  };
  if (put(stem, 0, 8) == 0) {
    put("PROGRAM", 0, 8);
  }
  put(extension, 8, 3);

  const std::size_t first_block = format.directory_blocks;
  std::ranges::copy(file, data.begin() + static_cast<std::ptrdiff_t>(first_block * block));
  // the last record is filled up with the end mark of a text
  const std::size_t records = (file.size() + kRecordBytes - 1) / kRecordBytes;
  std::fill(data.begin() + static_cast<std::ptrdiff_t>(first_block * block + file.size()),
            data.begin() + static_cast<std::ptrdiff_t>(first_block * block + records * kRecordBytes),
            static_cast<std::uint8_t>(0x1A));
  const std::size_t per_entry = wide ? 8 : 16;
  const std::size_t records_per_entry = per_entry * block / kRecordBytes;
  std::size_t entry_number = 0;
  for (std::size_t done = 0; done == 0 || done < needed; done += per_entry) {
    if (entry_number == format.entries) {
      throw DiskFormatError("the program is too long for the disk's directory");
    }
    std::array<std::uint8_t, kEntryBytes> entry{};
    std::ranges::copy(name, entry.begin() + 1);
    const std::size_t end = std::min(records, (entry_number + 1) * records_per_entry);
    const std::size_t extent = end == 0 ? 0 : (end - 1) / 128; // the last 16K that this entry has any of
    entry[12] = static_cast<std::uint8_t>(extent % 32);
    entry[14] = static_cast<std::uint8_t>(extent / 32);
    entry[15] = static_cast<std::uint8_t>(end - extent * 128);
    for (std::size_t i = 0; i < per_entry && done + i < needed; ++i) {
      const std::size_t number = first_block + done + i;
      if (wide) {
        entry[16 + i * 2] = static_cast<std::uint8_t>(number);
        entry[17 + i * 2] = static_cast<std::uint8_t>(number >> 8);
      } else {
        entry[16 + i] = static_cast<std::uint8_t>(number);
      }
    }
    std::ranges::copy(entry, data.begin() + static_cast<std::ptrdiff_t>(entry_number * kEntryBytes));
    ++entry_number;
  }

  // the data area in the sectors' own order
  std::vector<std::uint8_t> image(format.image_bytes(), kErased);
  const auto order = cpm_sector_order(format);
  const auto bytes = static_cast<std::size_t>(format.sector_size);
  for (std::size_t sector = 0; sector * bytes < data.size(); ++sector) {
    std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(sector * bytes), bytes,
                image.begin() + static_cast<std::ptrdiff_t>(cpm_sector_place(format, order, sector)));
  }
  return flux_from_cpm_sectors(image, format);
}

FluxDisk load_cpm_disk(std::span<const std::uint8_t> file, std::string_view name, std::string_view machine,
                       std::string_view program_format) {
  if (extension_of(name) == "com") {
    return cpm_disk_with_file(cpm_disk_format(program_format), name, file);
  }
  const bool has_header = is_imd(file) || is_td0(file) || is_copyqm(file) || is_cpc_dsk(file);
  if (!has_header) {
    for (const auto& format : kFormats) {
      if (has_common_word(format.machines, machine) && file.size() == format.image_bytes()) {
        return flux_from_cpm_sectors(file, format);
      }
    }
    if (const auto* format = identify_cpm_sectors(file, machine)) {
      return flux_from_cpm_sectors(file, *format);
    }
  }
  return load_disk_image(file);
}

} // namespace vitrine::devices

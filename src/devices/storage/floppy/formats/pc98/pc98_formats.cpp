// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5 diskimage/fd/fdd_xdf.c, fdd_dcp.c and fdd_nfd.c
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/pc98/pc98_formats.h"

#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/x68000/x68000_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// A revolution's cells: 250 kbit/s at 300 rpm, 500 kbit/s at 360 rpm and at 300 rpm.
constexpr int revolution_cells(Pc98Density density) {
  return density == Pc98Density::k2Dd ? 100'000 : density == Pc98Density::k2Hd ? k2HdRevolutionCells : 200'000;
}

// The same sectors on every track, but for N88-BASIC's 2HD disks: their first track is single density, of 128 bytes.
struct Layout {
  Pc98Density density;
  int cylinders;
  int sectors;
  int size_code;
  int gap3;
  bool first_track_fm = false;
};

constexpr std::size_t track_bytes(const Layout& layout, int track) {
  const std::size_t bytes = static_cast<std::size_t>(layout.sectors) * (std::size_t{128} << layout.size_code);
  return layout.first_track_fm && track == 0 ? bytes / 2 : bytes;
}

constexpr std::size_t disk_bytes(const Layout& layout) {
  std::size_t bytes = 0;
  for (int track = 0; track < layout.cylinders * 2; ++track) {
    bytes += track_bytes(layout, track);
  }
  return bytes;
}

constexpr Layout kLayouts[] = {
    {Pc98Density::k2Hd, 77, 8, 3, 116}, {Pc98Density::k2Hd, 80, 15, 2, 84}, {Pc98Density::k1440, 80, 18, 2, 84},
    {Pc98Density::k2Dd, 80, 9, 2, 80},  {Pc98Density::k2Dd, 80, 8, 2, 100}, {Pc98Density::k2Hd, 77, 26, 1, 54, true},
    {Pc98Density::k2Hd, 77, 26, 1, 54}, {Pc98Density::k2Hd, 77, 9, 3, 57},  {Pc98Density::k2Hd, 80, 8, 3, 116},
    {Pc98Density::k2Dd, 80, 16, 1, 51},
};

const Layout* layout_for(std::size_t bytes) {
  for (const Layout& layout : kLayouts) {
    if (disk_bytes(layout) == bytes) {
      return &layout;
    }
  }
  return nullptr;
}

std::uint32_t little32(std::span<const std::uint8_t> image, std::size_t at) {
  if (at + 4 > image.size()) {
    throw DiskFormatError("This disk image is cut short.");
  }
  return static_cast<std::uint32_t>(image[at] | image[at + 1] << 8 | image[at + 2] << 16) |
         static_cast<std::uint32_t>(image[at + 3]) << 24;
}

int little16(std::span<const std::uint8_t> image, std::size_t at) {
  if (at + 2 > image.size()) {
    throw DiskFormatError("This disk image is cut short.");
  }
  return image[at] | image[at + 1] << 8;
}

FluxDisk::Track build_track(const std::vector<TrackSector>& sectors, bool fm, int gap3) {
  return fm ? fm_format::build_standard_track(sectors) : mfm_format::build_standard_track(sectors, gap3);
}

// One track of a layout. No data is a track the image left out.
FluxDisk::Track track_from(const Layout& layout, int track, std::span<const std::uint8_t> data) {
  const std::size_t size = track_bytes(layout, track) / static_cast<std::size_t>(layout.sectors);
  const bool fm = layout.first_track_fm && track == 0;
  std::vector<TrackSector> sectors(static_cast<std::size_t>(layout.sectors));
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    TrackSector& sector = sectors[i];
    sector.c = static_cast<std::uint8_t>(track / 2);
    sector.h = static_cast<std::uint8_t>(track % 2);
    sector.r = static_cast<std::uint8_t>(i + 1);
    sector.n = static_cast<std::uint8_t>(fm ? layout.size_code - 1 : layout.size_code);
    if (data.empty()) {
      sector.data.assign(size, 0xE5);
    } else {
      const auto bytes = data.subspan(i * size, size);
      sector.data.assign(bytes.begin(), bytes.end());
    }
  }
  return build_track(sectors, fm, layout.gap3);
}

Pc98Disk from_layout(const Layout& layout, std::span<const std::uint8_t> data) {
  Pc98Disk result;
  result.density = layout.density;
  result.disk.declare_geometry(layout.cylinders, 2);
  std::size_t offset = 0;
  for (int track = 0; track < layout.cylinders * 2; ++track) {
    const std::size_t bytes = track_bytes(layout, track);
    result.disk.set_track(track / 2, track % 2, track_from(layout, track, data.subspan(offset, bytes)));
    offset += bytes;
  }
  return result;
}

// ---- FDI: Anex86's header of eight words, then the sectors ----

constexpr std::size_t kFdiHeader = 32;

struct Fdi {
  std::size_t data = 0;
  Layout layout{};
};

bool parse_fdi(std::span<const std::uint8_t> image, std::uint64_t file_size, Fdi& fdi) {
  if (image.size() < kFdiHeader || little32(image, 0) != 0) {
    return false;
  }
  const std::uint32_t type = little32(image, 4);
  const std::uint32_t header = little32(image, 8);
  const std::uint32_t size = little32(image, 16);
  const std::uint32_t sectors = little32(image, 20);
  const std::uint32_t surfaces = little32(image, 24);
  const std::uint32_t cylinders = little32(image, 28);
  if (header < kFdiHeader || header > file_size || sectors == 0 || sectors > 255 || surfaces != 2 || cylinders == 0 ||
      cylinders > 127) {
    return false;
  }
  int code = 0;
  while (code < 8 && (128U << code) != size) {
    ++code;
  }
  if (code == 8 || std::size_t{size} * sectors * surfaces * cylinders != file_size - header) {
    return false;
  }
  const std::uint32_t kind = type & 0xF0;
  const Pc98Density density = kind == 0x10 || kind == 0x70 || kind == 0xF0 ? Pc98Density::k2Dd
                              : kind == 0x30 || kind == 0xB0               ? Pc98Density::k1440
                                                                           : Pc98Density::k2Hd;
  // The gap that leaves the track with an eighth of its spare room at the end.
  const int room = revolution_cells(density) / 16 - 150 - static_cast<int>(sectors) * static_cast<int>(size + 62);
  const int gap = std::clamp(room * 7 / 8 / static_cast<int>(sectors), 1, 116);
  fdi.data = header;
  fdi.layout = {density, static_cast<int>(cylinders), static_cast<int>(sectors), code, gap};
  return true;
}

// ---- NFD: T98-Next's, with the FDC's result for each sector ----

constexpr std::string_view kNfdSignature = "T98FDDIMAGE.R";
constexpr std::size_t kNfdHeadSize = 0x110;
constexpr std::size_t kNfdProtect = 0x114;
constexpr std::size_t kNfdTable = 0x120;
constexpr std::size_t kNfdRecord = 16;
constexpr int kNfdTracks = 163;
constexpr int kNfdSectors = 26;

Pc98Density density_of(int bios_device) {
  switch (bios_device & 0xF0) {
  case 0x10:
  case 0x70:
    return Pc98Density::k2Dd;
  case 0x30:
    return Pc98Density::k1440;
  default:
    return Pc98Density::k2Hd;
  }
}

// `record` is a sector's entry, with its ST1 and ST2 at the same place in both revisions.
TrackSector sector_from(std::span<const std::uint8_t> record, std::span<const std::uint8_t> image, std::size_t offset,
                        int copies) {
  TrackSector sector;
  sector.c = record[0];
  sector.h = record[1];
  sector.r = record[2];
  sector.n = record[3];
  sector.deleted = record[5] != 0;
  const int st1 = record[8];
  const int st2 = record[9];
  const bool crc = (st1 & 0x20) != 0;
  sector.data_crc_error = crc && (st2 & 0x20) != 0;
  sector.id_crc_error = crc && (st2 & 0x20) == 0;
  sector.no_data = (st1 & 0x01) != 0 && (st2 & 0x01) != 0;
  const std::size_t size = std::size_t{128} << (sector.n & 7);
  if (offset + size * static_cast<std::size_t>(copies + 1) > image.size()) {
    throw DiskFormatError("This NFD image is cut short.");
  }
  const auto data = image.subspan(offset, size);
  sector.data.assign(data.begin(), data.end());
  for (int copy = 0; copy <= copies && copies > 0; ++copy) {
    const auto again = image.subspan(offset + size * static_cast<std::size_t>(copy), size);
    sector.weak_copies.emplace_back(again.begin(), again.end());
  }
  return sector;
}

Pc98Disk read_nfd(std::span<const std::uint8_t> image) {
  Pc98Disk result;
  result.disk.write_protected = image[kNfdProtect] != 0;
  result.disk.declare_geometry(77, 2);
  const bool second_revision = image[kNfdSignature.size()] == '1';
  std::size_t data = little32(image, kNfdHeadSize);
  bool density_known = false;
  for (int track = 0; track < kNfdTracks; ++track) {
    std::size_t record = 0;
    int count = kNfdSectors;
    int diagnostics = 0;
    if (second_revision) {
      const std::size_t head = little32(image, kNfdTable + static_cast<std::size_t>(track) * 4);
      if (head == 0) {
        continue;
      }
      count = little16(image, head);
      diagnostics = little16(image, head + 2);
      record = head + kNfdRecord;
    } else {
      record = kNfdTable + static_cast<std::size_t>(track * kNfdSectors) * kNfdRecord;
    }
    if (record + static_cast<std::size_t>(count + diagnostics) * kNfdRecord > image.size()) {
      throw DiskFormatError("This NFD image is cut short.");
    }
    std::vector<TrackSector> sectors;
    bool fm = true;
    for (int i = 0; i < count; ++i, record += kNfdRecord) {
      const auto entry = image.subspan(record, kNfdRecord);
      if (!second_revision && entry[0] == 0xFF) {
        continue;
      }
      if (!density_known) {
        result.density = density_of(entry[second_revision ? 11 : 10]);
        density_known = true;
      }
      const int copies = second_revision ? entry[10] : 0;
      fm = fm && entry[4] == 0;
      sectors.push_back(sector_from(entry, image, data, copies));
      data += sectors.back().data.size() * static_cast<std::size_t>(copies + 1);
    }
    // What a READ DIAGNOSTIC gave. The sectors already say what is on the track.
    for (int i = 0; i < diagnostics; ++i, record += kNfdRecord) {
      data += std::size_t{little32(image, record + 10)} * (image[record + 9] + std::size_t{1});
    }
    if (!sectors.empty()) {
      result.disk.set_track(track / 2, track % 2, build_track(sectors, fm, kSharp2D.gap3));
    }
  }
  return result;
}

// ---- DCP and DCU: a type, a map of the tracks that are there, and those tracks ----

constexpr std::size_t kDcpMap = 1;
constexpr std::size_t kDcpAll = 161;
constexpr std::size_t kDcpHeader = 162;

struct DcpType {
  int code;
  std::size_t layout; // in kLayouts
};

constexpr DcpType kDcpTypes[] = {{0x01, 0}, {0x02, 1}, {0x03, 2}, {0x04, 4}, {0x05, 3},
                                 {0x08, 7}, {0x11, 5}, {0x19, 9}, {0x21, 6}};

Pc98Disk read_dcp(std::span<const std::uint8_t> image) {
  const auto type = std::ranges::find(kDcpTypes, image.empty() ? -1 : int{image[0]}, &DcpType::code);
  if (type == std::end(kDcpTypes) || image.size() < kDcpHeader) {
    throw DiskFormatError("This DCP image is of a type that isn't known.");
  }
  const Layout& layout = kLayouts[type->layout];
  const bool all = image[kDcpAll] == 1;
  Pc98Disk result;
  result.density = layout.density;
  result.disk.declare_geometry(layout.cylinders, 2);
  std::size_t offset = kDcpHeader;
  for (int track = 0; track < layout.cylinders * 2; ++track) {
    const bool stored = all || image[kDcpMap + static_cast<std::size_t>(track)] == 1;
    const std::size_t bytes = stored ? track_bytes(layout, track) : 0;
    if (offset + bytes > image.size()) {
      throw DiskFormatError("This DCP image is cut short.");
    }
    result.disk.set_track(track / 2, track % 2, track_from(layout, track, image.subspan(offset, bytes)));
    offset += bytes;
  }
  return result;
}

// The density of a disk that doesn't say: by its track of middling length. (Not the longest: a protected disk has a few
// tracks written with more than a turn holds, or never formatted.)
Pc98Density measured_density(const FluxDisk& disk) {
  std::vector<int> lengths;
  for (int cylinder = 0; cylinder < disk.cylinders(); ++cylinder) {
    if (const auto track = disk.track(cylinder, 0); track && track->cell_count() > 0) {
      lengths.push_back(track->cell_count());
    }
  }
  if (lengths.empty()) {
    return Pc98Density::k2Dd;
  }
  const auto middle = lengths.begin() + static_cast<std::ptrdiff_t>(lengths.size() / 2);
  std::ranges::nth_element(lengths, middle);
  return *middle < 130'000 ? Pc98Density::k2Dd : *middle < 183'000 ? Pc98Density::k2Hd : Pc98Density::k1440;
}

const Layout& layout_of(const Pc98Disk& disk, Fdi& fdi) {
  if (disk.format == Pc98Disk::Format::Fdi) {
    (void)parse_fdi(disk.header, disk.header.size(), fdi);
    return fdi.layout;
  }
  const Layout* layout = layout_for(little32(disk.header, 0));
  if (layout == nullptr) {
    throw DiskFormatError("This disk isn't one of plain sectors.");
  }
  return *layout;
}

} // namespace

bool is_pc98_fdi(std::span<const std::uint8_t> head, std::uint64_t file_size) {
  Fdi fdi;
  return parse_fdi(head, file_size, fdi);
}

bool is_nfd(std::span<const std::uint8_t> image) {
  return image.size() > kNfdTable &&
         std::equal(kNfdSignature.begin(), kNfdSignature.end(), image.begin(),
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

Pc98Disk read_pc98_disk(std::span<const std::uint8_t> image, std::string_view extension) {
  Pc98Disk result;
  if (Fdi fdi; parse_fdi(image, image.size(), fdi)) {
    result = from_layout(fdi.layout, image.subspan(fdi.data));
    result.format = Pc98Disk::Format::Fdi;
    // Kept whole: what is parsed again when it is written is checked against the file's length.
    result.header.assign(image.begin(), image.end());
  } else if (is_nfd(image)) {
    result = read_nfd(image);
  } else if (is_d88(image)) {
    result.disk = flux_from_d88(image);
    // 2HD, or 2DD; a 1.44 MB disk is a 2HD one with more on its tracks.
    result.density = image[0x1B] == 0x20 ? measured_density(result.disk) : Pc98Density::k2Dd;
    if (image[0x1B] == 0x20 && result.density == Pc98Density::k2Dd) {
      result.density = Pc98Density::k2Hd;
    }
  } else if (extension == "dcp" || extension == "dcu" || extension == "d98") {
    result = read_dcp(image);
  } else if (is_known_disk_image(image)) {
    result.disk = load_disk_image(image);
    result.density = measured_density(result.disk);
    return result; // as long as it was captured
  } else if (const Layout* layout = layout_for(image.size())) {
    result = from_layout(*layout, image);
    result.format = Pc98Disk::Format::Raw;
    for (int byte = 0; byte < 4; ++byte) {
      result.header.push_back(static_cast<std::uint8_t>(image.size() >> (byte * 8)));
    }
  } else {
    throw DiskFormatError("This isn't a PC-98 disk image that Vitrine knows.");
  }
  result.disk = with_full_tracks(result.disk, revolution_cells(result.density));
  return result;
}

std::vector<std::uint8_t> pc98_sectors_from_flux(const Pc98Disk& disk) {
  Fdi fdi;
  const Layout& layout = layout_of(disk, fdi);
  std::vector<std::uint8_t> image;
  if (disk.format == Pc98Disk::Format::Fdi) {
    image.assign(disk.header.begin(), disk.header.begin() + static_cast<std::ptrdiff_t>(fdi.data));
  }
  WeakBitRng rng;
  for (int track = 0; track < layout.cylinders * 2; ++track) {
    const std::size_t start = image.size();
    const std::size_t bytes = track_bytes(layout, track);
    const std::size_t size = bytes / static_cast<std::size_t>(layout.sectors);
    image.resize(start + bytes, 0xE5);
    const auto cells = disk.disk.track(track / 2, track % 2);
    if (!cells) {
      continue;
    }
    const bool fm = layout.first_track_fm && track == 0;
    for (const DecodedSector& sector :
         fm ? fm_format::decode_sectors(*cells, rng) : mfm_format::decode_sectors(*cells, rng)) {
      if (sector.data.size() == size && sector.r >= 1 && sector.r <= layout.sectors) {
        std::ranges::copy(sector.data, image.begin() + static_cast<std::ptrdiff_t>(start + (sector.r - 1U) * size));
      }
    }
  }
  return image;
}

std::vector<std::uint8_t> pc98_d88_from_flux(const FluxDisk& disk, Pc98Density density) {
  std::vector<std::uint8_t> image = d88_from_flux(disk);
  image[0x1B] = density == Pc98Density::k2Dd ? 0x10 : 0x20;
  return image;
}

} // namespace vitrine::devices

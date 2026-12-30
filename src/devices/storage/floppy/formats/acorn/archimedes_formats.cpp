// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Dirk Best, Nigel Barnes (ADFS), Nigel Barnes (JFD and APD)
// Derived from: MAME @ db241df3f0 src/lib/formats/acorn_dsk.cpp, jfd_dsk.cpp and apd_dsk.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/acorn/archimedes_formats.h"

#include "common/compress.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <string_view>

namespace vitrine::devices {
namespace {
constexpr unsigned kSectorBytes = 1024;
constexpr unsigned kTracks = 160;
constexpr unsigned kDouble = 5;
constexpr unsigned kHigh = 10;
constexpr unsigned kGap = 90;
constexpr unsigned kAbsent = 0xffffffff;

// All offsets in the JFD sector and data tables are relative to their
// respective starts. Check ranges before forming an iterator or reading a word.
std::span<const std::uint8_t> field(std::span<const std::uint8_t> data, std::size_t offset, std::size_t length) {
  if (offset > data.size() || length > data.size() - offset) {
    throw DiskFormatError("The Archimedes disc has an incomplete track or sector.");
  }
  return data.subspan(offset, length);
}

unsigned word(std::span<const std::uint8_t> data, std::size_t offset) {
  const auto bytes = field(data, offset, 4);
  return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (static_cast<unsigned>(bytes[3]) << 24);
}

bool starts_with(std::span<const std::uint8_t> data, std::string_view mark) {
  return data.size() >= mark.size() && std::equal(mark.begin(), mark.end(), data.begin());
}

FluxDisk load_adf(std::span<const std::uint8_t> data) {
  const auto kind = adf_kind(data);
  if (kind == AdfKind::None) {
    throw DiskFormatError("Expected an 800 KB or 1600 KB ADFS disc.");
  }
  const unsigned count = kind == AdfKind::High ? kHigh : kDouble;
  FluxDisk disk;
  for (unsigned track = 0; track < kTracks; ++track) {
    std::vector<TrackSector> sectors;
    for (unsigned index = 0; index < count; ++index) {
      auto& sector = sectors.emplace_back();
      sector.c = static_cast<std::uint8_t>(track / 2);
      sector.h = static_cast<std::uint8_t>(track % 2);
      sector.r = static_cast<std::uint8_t>(index);
      sector.n = 3;
      const auto rest = data.subspan(std::min(data.size(), std::size_t{track * count + index} * kSectorBytes));
      const auto bytes = rest.first(std::min<std::size_t>(rest.size(), kSectorBytes));
      sector.data.assign(bytes.begin(), bytes.end());
      sector.data.resize(kSectorBytes);
    }
    disk.set_track(static_cast<int>(track / 2), static_cast<int>(track % 2),
                   mfm_format::build_standard_track(sectors, kGap));
  }
  return disk;
}

FluxDisk load_apd(std::span<const std::uint8_t> data) {
  // APDX0001 has three MSB-first bit streams per surface, one per density.
  constexpr unsigned kSurfaces = 166;
  constexpr unsigned kData = 8 + 12 * kSurfaces;
  std::size_t offset = kData;
  FluxDisk disk;
  for (unsigned track = 0; track < kSurfaces; ++track) {
    for (unsigned density = 0; density < 3; ++density) {
      const auto bits = word(data, 8 + track * 12 + density * 4);
      if (bits == 0) {
        continue;
      }
      if (bits > 500000) {
        throw DiskFormatError("The APD track exceeds one floppy revolution.");
      }
      const auto bytes = field(data, offset, (bits + 7) / 8);
      MfmTrackWriter writer;
      writer.write_raw_cells(bytes, static_cast<int>(bits));
      disk.set_track(static_cast<int>(track / 2), static_cast<int>(track % 2), writer.build());
      offset += bytes.size();
    }
  }
  return disk;
}

FluxDisk load_jfd(std::span<const std::uint8_t> data) {
  constexpr unsigned kTracksOffset = 24;
  constexpr unsigned kSectorsOffset = 28;
  constexpr unsigned kDataOffset = 32;
  const auto tracks = word(data, kTracksOffset);
  const auto sectors = word(data, kSectorsOffset);
  const auto payload = word(data, kDataOffset);
  if (tracks < 36 || sectors <= tracks || sectors - tracks > 4 * 256 || (sectors - tracks) % 4 != 0 ||
      payload < sectors || payload > data.size()) {
    throw DiskFormatError("Invalid JFD table offsets.");
  }
  const auto table = data.subspan(sectors, payload - sectors);
  const auto body = data.subspan(payload);
  FluxDisk disk;
  for (unsigned track = 0; track < (sectors - tracks) / 4; ++track) {
    std::size_t offset = word(data, tracks + track * 4);
    if (offset == kAbsent) {
      continue;
    }
    std::vector<TrackSector> entries;
    bool single_density = false;
    const auto cylinder = static_cast<int>(track / 2);
    const auto side = static_cast<int>(track % 2);
    for (;; offset += 8) {
      const auto header = word(table, offset);
      if (header == kAbsent) {
        break;
      }
      if (entries.size() >= 256) {
        throw DiskFormatError("The JFD sector list is too long.");
      }
      const std::size_t start = word(table, offset + 4);
      if ((header & 0x100000) != 0) { // DiscOp 3, a byte stream for the whole track
        const auto length = word(body, start);
        if (length > 65536) {
          throw DiskFormatError("The JFD DiscOp track is too long.");
        }
        MfmTrackWriter writer;
        writer.write_bytes(field(body, start + 4, length));
        disk.set_track(cylinder, side, writer.build());
        entries.clear();
        break;
      }
      if (entries.empty()) {
        single_density = ((header >> 16) & 15) == 1;
      }
      auto& sector = entries.emplace_back();
      sector.c = static_cast<std::uint8_t>(cylinder);
      sector.h = static_cast<std::uint8_t>(side);
      sector.r = static_cast<std::uint8_t>(header >> 8);
      sector.n = header & 3;
      sector.id_crc_error = (header & 0x10) != 0;
      sector.data_crc_error = (header & 0x20) != 0;
      sector.no_data = start == kAbsent;
      if (!sector.no_data) {
        const auto bytes = field(body, start, static_cast<std::size_t>(sector.size_bytes()));
        sector.data.assign(bytes.begin(), bytes.end());
      }
    }
    if (!entries.empty()) {
      disk.set_track(cylinder, side,
                     single_density ? fm_format::build_standard_track(entries, 10)
                                    : mfm_format::build_standard_track(entries, kGap));
    }
  }
  return disk;
}
} // namespace

// Images are often without the blank end of the disc, or have a sector or two too many: what is missing reads as zeros,
// and what is over is left out.
AdfKind adf_kind(std::span<const std::uint8_t> data) {
  constexpr std::size_t kLeast = 32 * kSectorBytes;
  constexpr std::size_t kOver = 8 * kSectorBytes;
  constexpr std::size_t kDoubleBytes = std::size_t{kTracks} * kDouble * kSectorBytes;
  constexpr std::size_t kHighBytes = std::size_t{kTracks} * kHigh * kSectorBytes;
  if (is_gzip(data) || starts_with(data, "JFDI") || starts_with(data, "APDX0001") || data.size() < kLeast ||
      data.size() > kHighBytes + kOver) {
    return AdfKind::None;
  }
  return data.size() > kDoubleBytes + kOver ? AdfKind::High : AdfKind::Double;
}

FluxDisk load_archimedes_disc(std::span<const std::uint8_t> data) {
  std::optional<std::vector<std::uint8_t>> expanded;
  if (is_gzip(data)) {
    expanded = gunzip(data);
    if (!expanded) {
      throw DiskFormatError("The compressed disc could not be read.");
    }
    data = *expanded;
  }
  if (starts_with(data, "JFDI")) {
    return load_jfd(data);
  }
  if (starts_with(data, "APDX0001")) {
    return load_apd(data);
  }
  return load_adf(data);
}

std::vector<std::uint8_t> write_archimedes_adf(const FluxDisk& disk, bool high_density) {
  const auto count = high_density ? kHigh : kDouble;
  std::vector<std::uint8_t> image(kTracks * count * kSectorBytes);
  WeakBitRng rng;
  for (unsigned track = 0; track < kTracks; ++track) {
    const auto flux = disk.track(static_cast<int>(track / 2), static_cast<int>(track % 2));
    if (!flux) {
      throw DiskFormatError("An ADF requires both sides of all 80 cylinders.");
    }
    unsigned found = 0;
    for (const auto& sector : mfm_format::decode_sectors(*flux, rng)) {
      if (sector.r < count && sector.has_data && sector.data.size() == kSectorBytes && sector.id_crc_ok &&
          sector.data_crc_ok) {
        std::copy(sector.data.begin(), sector.data.end(), image.begin() + (track * count + sector.r) * kSectorBytes);
        found |= 1u << sector.r;
      }
    }
    if (found != (1u << count) - 1) {
      throw DiskFormatError("An ADF cannot preserve the missing or damaged sectors on this disc.");
    }
  }
  return image;
}

} // namespace vitrine::devices

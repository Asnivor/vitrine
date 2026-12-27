// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/microbee/disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cctype>

namespace vitrine::cores::microbee {

namespace {

constexpr int kMicrobeeSectors = 10;
constexpr int kMicrobeeSectorSize = 512;
constexpr int kMicrobeeGap3 = 23;

std::string extension_of(const std::string& name) {
  const auto dot = name.rfind('.');
  std::string ext = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (auto& c : ext) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return ext;
}

devices::DiskGeometry geometry_of(const std::string& ext, std::size_t size) {
  devices::DiskGeometry g;
  g.sectors_per_track = kMicrobeeSectors;
  g.sector_size = kMicrobeeSectorSize;
  g.first_sector_id = 1;
  g.gap3 = kMicrobeeGap3;
  if (ext == "ss80") {
    g.cylinders = 80;
    g.heads = 1;
  } else if (ext == "ds40") {
    g.cylinders = 40;
    g.heads = 2;
  } else if (ext == "ds80") {
    g.cylinders = 80;
    g.heads = 2;
  } else if (size == 80u * 2u * kMicrobeeSectors * kMicrobeeSectorSize) {
    g.cylinders = 80;
    g.heads = 2;
  } else if (size == 40u * 2u * kMicrobeeSectors * kMicrobeeSectorSize) {
    g.cylinders = 40;
    g.heads = 2;
  } else if (size == 80u * kMicrobeeSectors * kMicrobeeSectorSize) {
    g.cylinders = 80;
    g.heads = 1;
  } else {
    throw devices::DiskFormatError("not a Microbee disk image: " + std::to_string(size) + " bytes");
  }
  return g;
}

std::vector<std::uint8_t> raw_from_flux(const devices::FluxDisk& disk) {
  const int cylinders = std::max(disk.cylinders(), 0);
  const int sides = std::max(disk.sides(), 1);
  std::vector<std::uint8_t> out(static_cast<std::size_t>(cylinders) * static_cast<std::size_t>(sides) *
                                    kMicrobeeSectors * kMicrobeeSectorSize,
                                0);
  devices::WeakBitRng rng;
  for (int cylinder = 0; cylinder < cylinders; ++cylinder) {
    for (int side = 0; side < sides; ++side) {
      const auto track = disk.track(cylinder, side);
      if (!track) {
        continue;
      }
      const auto base = (static_cast<std::size_t>(cylinder) * static_cast<std::size_t>(sides) +
                         static_cast<std::size_t>(side)) *
                        kMicrobeeSectors * kMicrobeeSectorSize;
      for (const auto& sector : devices::mfm_format::decode_sectors(*track, rng)) {
        if (sector.r >= 1 && sector.r <= kMicrobeeSectors && sector.has_data) {
          const auto at = base + static_cast<std::size_t>(sector.r - 1) * kMicrobeeSectorSize;
          std::copy_n(sector.data.begin(), std::min<std::size_t>(kMicrobeeSectorSize, sector.data.size()),
                      out.begin() + static_cast<std::ptrdiff_t>(at));
        }
      }
    }
  }
  return out;
}

} // namespace

devices::FluxDisk load_microbee_disk(std::span<const std::uint8_t> data, const std::string& name) {
  if (devices::is_flux_image(data)) {
    return devices::load_disk_image(data);
  }
  const std::string ext = extension_of(name);
  if (devices::is_cpc_dsk(data) || ext == "dsk" || ext == "edsk") {
    return devices::flux_from_cpc_dsk(data);
  }
  const auto geometry = geometry_of(ext, data.size());
  const auto expected = static_cast<std::size_t>(geometry.cylinders) * static_cast<std::size_t>(geometry.heads) *
                        kMicrobeeSectors * kMicrobeeSectorSize;
  if (data.size() != expected) {
    throw devices::DiskFormatError("not a Microbee disk image: " + std::to_string(data.size()) + " bytes for " +
                                   std::to_string(geometry.cylinders) + " tracks, " +
                                   std::to_string(geometry.heads) + " sides");
  }
  std::vector<std::uint8_t> ordered;
  std::span<const std::uint8_t> source = data;
  if (ext == "img" && geometry.heads > 1) {
    // TOSEC's .img keeps a side's tracks together (all side 0, then all side 1); the flux builder
    // wants cylinder by cylinder.
    const std::size_t track_bytes =
        static_cast<std::size_t>(kMicrobeeSectors) * kMicrobeeSectorSize;
    ordered.resize(data.size());
    for (int cylinder = 0; cylinder < geometry.cylinders; ++cylinder) {
      for (int side = 0; side < geometry.heads; ++side) {
        const auto from = (static_cast<std::size_t>(side) * static_cast<std::size_t>(geometry.cylinders) +
                           static_cast<std::size_t>(cylinder)) *
                          track_bytes;
        const auto to = (static_cast<std::size_t>(cylinder) * static_cast<std::size_t>(geometry.heads) +
                         static_cast<std::size_t>(side)) *
                        track_bytes;
        std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(from), track_bytes,
                    ordered.begin() + static_cast<std::ptrdiff_t>(to));
      }
    }
    source = ordered;
  }
  devices::FluxDisk disk = devices::flux_from_raw_sectors(source, geometry);
  disk.declare_geometry(geometry.cylinders, geometry.heads);
  return disk;
}

std::optional<WrittenMicrobeeDisk> write_microbee_disk(const devices::FluxDisk& disk, const std::string& name) {
  const std::string ext = extension_of(name);
  if (ext == "ss80" || ext == "ds40" || ext == "ds80" || ext == "img") {
    auto image = raw_from_flux(disk);
    if (ext == "img" && disk.sides() > 1) {
      const std::size_t track_bytes = static_cast<std::size_t>(kMicrobeeSectors) * kMicrobeeSectorSize;
      std::vector<std::uint8_t> ordered(image.size());
      for (int cylinder = 0; cylinder < disk.cylinders(); ++cylinder) {
        for (int side = 0; side < disk.sides(); ++side) {
          const auto from = (static_cast<std::size_t>(cylinder) * static_cast<std::size_t>(disk.sides()) +
                             static_cast<std::size_t>(side)) *
                            track_bytes;
          const auto to = (static_cast<std::size_t>(side) * static_cast<std::size_t>(disk.cylinders()) +
                           static_cast<std::size_t>(cylinder)) *
                          track_bytes;
          std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(from), track_bytes,
                      ordered.begin() + static_cast<std::ptrdiff_t>(to));
        }
      }
      image = std::move(ordered);
    }
    return devices::checked_disk(disk, std::move(image), ext, [&name](auto d) { return load_microbee_disk(d, name); });
  }
  return WrittenMicrobeeDisk{devices::edsk_from_flux(disk), "dsk"};
}

} // namespace vitrine::cores::microbee

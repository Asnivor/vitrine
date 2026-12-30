// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ti99/disk_image.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vitrine::cores::ti99 {
namespace {
using namespace devices;
constexpr int kSectorBytes = 256;
constexpr int kPc99Track = 3253; // FM track dump including gaps, ti99_dsk.cpp format notes
constexpr int kMaxTracks = 80;

int logical_track(int cylinder, int side, int tracks) {
  return side * tracks + (side == 0 ? cylinder : tracks - 1 - cylinder);
}

bool size_geometry(std::size_t bytes, int& tracks, int& sectors, int& sides, bool& mfm) {
  switch (bytes) {
  case 92160:
    tracks = 40;
    sectors = 9;
    sides = 1;
    mfm = false;
    return true; // SSSD
  case 163840:
    tracks = 40;
    sectors = 16;
    sides = 1;
    mfm = true;
    return true; // SSDD 16
  case 184320:
    tracks = 40;
    sectors = 9;
    sides = 2;
    mfm = false;
    return true; // DSSD
  case 327680:
    tracks = 40;
    sectors = 16;
    sides = 2;
    mfm = true;
    return true; // DSDD 16
  case 368640:
    tracks = 40;
    sectors = 18;
    sides = 2;
    mfm = true;
    return true; // DSDD
  case 737280:
    tracks = 80;
    sectors = 18;
    sides = 2;
    mfm = true;
    return true; // DSDD 80
  case 1474560:
    tracks = 80;
    sectors = 36;
    sides = 2;
    mfm = true;
    return true; // DSQD
  default:
    return false;
  }
}
} // namespace

std::vector<std::string> disk_extensions() { return with_flux_extensions({"dsk"}); }

DiskMedium read_disk_image(std::span<const std::uint8_t> image) {
  constexpr int kDefaultTracks = 40;
  DiskMedium medium;
  medium.disk = std::make_shared<FluxDisk>();

  if (is_flux_image(image)) {
    try {
      *medium.disk = load_disk_image(image);
    } catch (const DiskFormatError& error) {
      throw std::runtime_error(error.what());
    }
    return medium;
  }

  if (image.size() == static_cast<std::size_t>(2 * kDefaultTracks * kPc99Track)) {
    // PC99 track dump: 40 tracks a side of FM track bytes, address marks as ordinary bytes.
    medium.tracks = kDefaultTracks;
    medium.sectors = 9;
    medium.sides = 2;
    medium.mfm = false;
    for (int side = 0; side < medium.sides; ++side) {
      for (int cylinder = 0; cylinder < medium.tracks; ++cylinder) {
        std::vector<TrackSector> sectors;
        const auto track =
            image.subspan(static_cast<std::size_t>((side * medium.tracks + cylinder) * kPc99Track), kPc99Track);
        for (std::size_t i = 0; i + 8 + kSectorBytes < track.size() && sectors.size() < 9; ++i) {
          if (track[i] != 0xfe || track[i + 1] != cylinder || track[i + 2] != side || track[i + 4] != 1) {
            continue;
          }
          for (auto mark = i + 7; mark < i + 50 && mark + 1 + kSectorBytes <= track.size(); ++mark) {
            if (track[mark] == 0xfb || track[mark] == 0xf8) {
              const auto data = track.subspan(mark + 1, kSectorBytes);
              sectors.push_back(
                  {track[i + 1], track[i + 2], track[i + 3], 1, {data.begin(), data.end()}, track[mark] == 0xf8});
              i = mark + kSectorBytes;
              break;
            }
          }
        }
        medium.disk->set_track(cylinder, side, fm_format::build_standard_track(sectors));
      }
    }
    medium.disk->declare_geometry(medium.tracks, medium.sides);
    return medium;
  }

  // Sector dump (V9T9) format: a header sector identifies the geometry; the image size is the fallback.
  int tracks = 0, sectors = 0, sides = 0;
  bool mfm = false;
  const bool have_size = size_geometry(image.size(), tracks, sectors, sides, mfm);
  bool have_vib = image.size() >= 256 && image[0x0d] == 'D' && image[0x0e] == 'S' && image[0x0f] == 'K';
  if (have_vib) {
    const int vib_sectors = image[0x0c], vib_tracks = image[0x11], vib_sides = image[0x12], vib_density = image[0x13];
    const bool plausible = vib_sectors >= 8 && vib_sectors <= 36 && vib_tracks >= 35 && vib_tracks <= kMaxTracks &&
                           (vib_sides == 1 || vib_sides == 2) && vib_density <= 3;
    if (plausible) {
      tracks = vib_tracks;
      sectors = vib_sectors;
      sides = vib_sides;
      mfm = vib_density >= 2;
      if (sectors == 16 && have_size && image.size() == 368640) {
        sectors = 18; // MAME's ti99_dsk correction: a 16-sector VIB on a 368640-byte image is 18 sectors
      }
      if (sectors < 8 || sectors > 36) {
        have_vib = false;
      }
    } else {
      have_vib = false;
    }
  }
  if (!have_vib && !have_size) {
    throw std::runtime_error("This is neither a TI sector dump nor a PC99 track dump.");
  }
  const std::size_t needed = static_cast<std::size_t>(tracks) * sides * sectors * kSectorBytes;
  if (image.size() < needed) {
    throw std::runtime_error("The TI disk image is too short for its geometry.");
  }
  medium.tracks = tracks;
  medium.sectors = sectors;
  medium.sides = sides;
  medium.mfm = mfm;
  const int interleave = sectors == 18 ? 11 : sectors == 16 ? 9 : 7;
  const int skew = sectors < 10 ? 6 : 0;
  const int gap3 = sectors == 16 ? 50 : sectors == 18 ? 21 : 78;
  for (int side = 0; side < sides; ++side) {
    for (int cylinder = 0; cylinder < tracks; ++cylinder) {
      std::vector<TrackSector> list;
      list.reserve(static_cast<std::size_t>(sectors));
      const int logical = logical_track(cylinder, side, tracks);
      int sector = (cylinder * skew) % sectors;
      for (int position = 0; position < sectors; ++position) {
        const auto* data = image.data() + static_cast<std::size_t>(logical * sectors + sector) * kSectorBytes;
        list.push_back({static_cast<std::uint8_t>(cylinder),
                        static_cast<std::uint8_t>(side),
                        static_cast<std::uint8_t>(sector),
                        1,
                        {data, data + kSectorBytes}});
        sector = (sector + interleave) % sectors;
      }
      medium.disk->set_track(
          cylinder, side, mfm ? mfm_format::build_standard_track(list, gap3) : fm_format::build_standard_track(list));
    }
  }
  medium.disk->declare_geometry(tracks, sides);
  return medium;
}

std::optional<emu::MediaBay::Written> written_disk_image(const DiskMedium& medium, std::string_view name) {
  if (!medium.disk || !medium.disk->has_writes()) {
    return std::nullopt;
  }
  if (medium.disk->captured) {
    return written_capture(*medium.disk, name);
  }
  const std::size_t track_bytes = static_cast<std::size_t>(medium.sectors) * kSectorBytes;
  std::vector<std::uint8_t> image(static_cast<std::size_t>(medium.tracks) * medium.sides * track_bytes, 0);
  WeakBitRng random(0);
  for (int side = 0; side < medium.sides; ++side) {
    for (int cylinder = 0; cylinder < medium.tracks; ++cylinder) {
      const auto track = medium.disk->track(cylinder, side);
      if (!track) {
        continue;
      }
      const auto sectors =
          medium.mfm ? mfm_format::decode_sectors(*track, random) : fm_format::decode_sectors(*track, random);
      for (const auto& sector : sectors) {
        if (sector.r < medium.sectors && sector.data.size() == kSectorBytes) {
          const auto offset = static_cast<std::size_t>(logical_track(cylinder, side, medium.tracks)) * track_bytes +
                              static_cast<std::size_t>(sector.r) * kSectorBytes;
          std::copy(sector.data.begin(), sector.data.end(), image.begin() + static_cast<std::ptrdiff_t>(offset));
        }
      }
    }
  }
  return emu::MediaBay::Written{std::move(image), "dsk"};
}

} // namespace vitrine::cores::ti99

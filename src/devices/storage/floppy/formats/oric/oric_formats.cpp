// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright-holders: Olivier Galibert
// Derived from: MAME @ db241df3f0
//               src/lib/formats/oric_dsk.cpp (the MFM_DISK track bytes to cells: the A1 and C2 syncs, the
//   fields copied after a mark; the Jasmin image's layout and interleave), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later: Vitrine's FluxDisk, the ORICDISK
//   format and the MFM_DISK writer.

#include "devices/storage/floppy/formats/oric/oric_formats.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace vitrine::devices {

namespace {

constexpr int kTrackBytes = 6250;  // a 300 rpm revolution at 250 kbit/s
constexpr int kTrackSlot = 6400;

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at] | d[at + 1] << 8 | d[at + 2] << 16) | static_cast<std::uint32_t>(d[at + 3]) << 24;
}

void put_le32(std::vector<std::uint8_t>& d, std::size_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    d[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
  }
}

// One MFM_DISK track's bytes as cells: A1 A1 A1 and C2 C2 C2 written as syncs, and after an ID or data mark its
// field copied as data whatever it holds (a field of A1s isn't a sync). A checksum of F7 F7 is no checksum but the
// controller's command to write one, in images made from what a formatter sent it (*Magnetix*): the real one is written.
std::shared_ptr<const MfmTrack> track_from_bytes(std::span<const std::uint8_t> t) {
  MfmTrackWriter w;
  int sector_size = 128;
  const int n = static_cast<int>(t.size());
  const auto at = [&](int i) -> std::uint8_t { return i < n ? t[static_cast<std::size_t>(i)] : 0; };
  for (int i = 0; i < n; ++i) {
    if (at(i) == 0xC2 && at(i + 1) == 0xC2 && at(i + 2) == 0xC2) {
      w.write_sync_c2();
      w.write_sync_c2();
      w.write_sync_c2();
      i += 2;
      continue;
    }
    if (at(i) == 0xA1 && at(i + 1) == 0xA1 && at(i + 2) == 0xA1) {
      w.write_sync_a1();
      w.write_sync_a1();
      w.write_sync_a1();
      int copy = 0;
      if (at(i + 3) == 0xFE) {
        copy = 7;  // the mark, C H R N and the CRC
        sector_size = 128 << (at(i + 7) & 3);
      } else if (at(i + 3) == 0xFB || at(i + 3) == 0xF8) {
        copy = sector_size + 3;
      }
      constexpr std::uint8_t kWriteChecksum = 0xF7;
      const bool computed = copy != 0 && at(i + 1 + copy) == kWriteChecksum && at(i + 2 + copy) == kWriteChecksum;
      std::uint16_t crc = 0xCDB4;  // of the three A1s
      for (int j = 0; j < copy; ++j) {
        auto byte = at(i + 3 + j);
        if (j < copy - 2) {
          crc = crc16::update(crc, byte);
        } else if (computed) {
          byte = static_cast<std::uint8_t>(j == copy - 2 ? crc >> 8 : crc & 0xFF);
        }
        w.write_byte(byte);
      }
      i += 2 + copy;
      continue;
    }
    w.write_byte(at(i));
  }
  return w.build();
}

// The cells read back as bytes from cell 0, in step with the syncs: the byte grid moves to each sync found off
// it (a sector the machine wrote need not be in step with the image's bytes).
std::vector<std::uint8_t> bytes_from_track(const MfmTrack& track) {
  std::vector<std::uint8_t> out;
  out.reserve(kTrackBytes);
  WeakBitRng rng(0);
  MfmTrackReader reader(track, rng);
  const int n = track.cell_count();
  int pos = 0;
  while (pos + 16 <= n && static_cast<int>(out.size()) < kTrackBytes) {
    // a sync starting within this byte's cells, off the grid: start again there
    int shift = 0;
    // (a pair of them: a lone pattern can turn up across the boundary of a sync and the byte before it)
    for (int k = 1; k < 16 && pos + k + 32 <= n; ++k) {
      const auto w = track.window16(pos + k);
      if ((w == MfmTrackWriter::kSyncA1 || w == MfmTrackWriter::kSyncC2) && track.window16(pos + k + 16) == w) {
        shift = k;
        break;
      }
    }
    if (shift != 0 && track.window16(pos) != MfmTrackWriter::kSyncA1 && track.window16(pos) != MfmTrackWriter::kSyncC2) {
      pos += shift;
    }
    out.push_back(reader.read_byte_at(pos));
    pos += 16;
  }
  out.resize(kTrackBytes, 0x4E);
  return out;
}

FluxDisk flux_from_sectors(std::span<const std::uint8_t> data, int sides, int tracks, int sectors, int gap3) {
  FluxDisk disk;
  disk.declare_geometry(tracks, sides);
  for (int side = 0; side < sides; ++side) {
    for (int track = 0; track < tracks; ++track) {
      std::vector<TrackSector> ts;
      for (int s = 0; s < sectors; ++s) {
        TrackSector sec;
        sec.c = static_cast<std::uint8_t>(track);
        sec.h = static_cast<std::uint8_t>(side);
        sec.r = static_cast<std::uint8_t>(s + 1);
        sec.n = 1;
        const std::size_t at = (static_cast<std::size_t>(side) * tracks * sectors + static_cast<std::size_t>(track) * sectors + s) * 256;
        sec.data.assign(256, 0);
        if (at < data.size()) {
          std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(at), std::min<std::size_t>(256, data.size() - at),
                      sec.data.begin());
        }
        ts.push_back(std::move(sec));
      }
      disk.set_track(track, side, mfm_format::build_standard_track(ts, gap3));
    }
  }
  return disk;
}

} // namespace

bool is_oric_mfm_disk(std::span<const std::uint8_t> d) {
  if (d.size() < 256 || std::memcmp(d.data(), "MFM_DISK", 8) != 0) {
    return false;
  }
  const auto sides = le32(d, 8);
  const auto tracks = le32(d, 12);
  return sides >= 1 && sides <= 2 && tracks >= 1 && tracks <= 100;
}

FluxDisk flux_from_oric_mfm_disk(std::span<const std::uint8_t> d) {
  if (!is_oric_mfm_disk(d)) {
    throw DiskFormatError("not an Oric MFM_DISK image");
  }
  const int sides = static_cast<int>(le32(d, 8));
  const int tracks = static_cast<int>(le32(d, 12));
  FluxDisk disk;
  disk.declare_geometry(tracks, sides);
  for (int side = 0; side < sides; ++side) {
    for (int track = 0; track < tracks; ++track) {
      const std::size_t at = 256 + static_cast<std::size_t>(kTrackSlot) * (static_cast<std::size_t>(tracks) * side + track);
      if (at >= d.size()) {
        continue;  // a short image: the rest unformatted
      }
      const auto len = std::min<std::size_t>(kTrackBytes, d.size() - at);
      disk.set_track(track, side, track_from_bytes(d.subspan(at, len)));
    }
  }
  return disk;
}

bool is_oric_old_disk(std::span<const std::uint8_t> d) {
  if (d.size() < 256 || std::memcmp(d.data(), "ORICDISK", 8) != 0) {
    return false;
  }
  const auto sides = le32(d, 8), tracks = le32(d, 12), sectors = le32(d, 16);
  return sides >= 1 && sides <= 2 && tracks >= 1 && tracks <= 100 && sectors >= 1 && sectors <= 19;
}

FluxDisk flux_from_oric_old_disk(std::span<const std::uint8_t> d) {
  if (!is_oric_old_disk(d)) {
    throw DiskFormatError("not an Oric ORICDISK image");
  }
  const int sectors = static_cast<int>(le32(d, 16));
  // as many sectors of 256 bytes as fit the revolution: the gap shrinks for 18 or 19
  const int gap3 = sectors <= 16 ? 54 : sectors == 17 ? 38 : 20;
  return flux_from_sectors(d.subspan(256), static_cast<int>(le32(d, 8)), static_cast<int>(le32(d, 12)), sectors, gap3);
}

bool is_oric_jasmin_raw(std::span<const std::uint8_t> d) {
  return d.size() == 41u * 17 * 256 || d.size() == 41u * 17 * 256 * 2;
}

FluxDisk flux_from_oric_jasmin_raw(std::span<const std::uint8_t> d) {
  if (!is_oric_jasmin_raw(d)) {
    throw DiskFormatError("not a Jasmin disk image");
  }
  const int heads = d.size() == 41u * 17 * 256 ? 1 : 2;
  FluxDisk disk;
  disk.declare_geometry(41, heads);
  for (int head = 0; head < heads; ++head) {
    for (int track = 0; track < 41; ++track) {
      std::vector<TrackSector> ts;
      for (int s = 0; s < 17; ++s) {
        // MAME's interleave: the sectors laid down from (6 x (track + 1)) mod 17
        const int sector = (s + 6 * (track + 1)) % 17;
        TrackSector sec;
        sec.c = static_cast<std::uint8_t>(track);
        sec.h = static_cast<std::uint8_t>(head);
        sec.r = static_cast<std::uint8_t>(sector + 1);
        sec.n = 1;
        const auto at = static_cast<std::size_t>(256 * (sector + track * 17 + head * 17 * 41));
        sec.data.assign(d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(at + 256));
        ts.push_back(std::move(sec));
      }
      disk.set_track(track, head, mfm_format::build_standard_track(ts, 38));
    }
  }
  return disk;
}

bool is_oric_disk(std::span<const std::uint8_t> d) {
  return is_oric_mfm_disk(d) || is_oric_old_disk(d) || is_oric_jasmin_raw(d);
}

FluxDisk load_oric_disk(std::span<const std::uint8_t> d) {
  if (is_oric_mfm_disk(d)) {
    return flux_from_oric_mfm_disk(d);
  }
  if (is_oric_old_disk(d)) {
    return flux_from_oric_old_disk(d);
  }
  if (is_oric_jasmin_raw(d)) {
    return flux_from_oric_jasmin_raw(d);
  }
  throw DiskFormatError("not an Oric disk image");
}

std::vector<std::uint8_t> oric_mfm_disk_from_flux(const FluxDisk& disk) {
  const int sides = std::max(1, disk.sides());
  const int tracks = std::max(1, disk.cylinders());
  std::vector<std::uint8_t> out(256 + static_cast<std::size_t>(kTrackSlot) * sides * tracks, 0);
  std::memcpy(out.data(), "MFM_DISK", 8);
  put_le32(out, 8, static_cast<std::uint32_t>(sides));
  put_le32(out, 12, static_cast<std::uint32_t>(tracks));
  put_le32(out, 16, 1);
  for (int side = 0; side < sides; ++side) {
    for (int track = 0; track < tracks; ++track) {
      const std::size_t at = 256 + static_cast<std::size_t>(kTrackSlot) * (static_cast<std::size_t>(tracks) * side + track);
      const auto t = disk.track(track, side);
      if (!t) {
        std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(at), kTrackBytes, std::uint8_t{0x4E});
        continue;
      }
      const auto bytes = bytes_from_track(*t);
      std::copy(bytes.begin(), bytes.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
    }
  }
  return out;
}

} // namespace vitrine::devices

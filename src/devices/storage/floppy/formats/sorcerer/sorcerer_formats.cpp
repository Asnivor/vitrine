// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/lib/formats/sorc_dsk.cpp (the 332,640-byte Exidy Sorcerer disk layout: 77 tracks of
//               16 sectors of 270 bytes, the 256-byte data field at offset 13)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Exidy Sorcerer's Micropolis disk images: 77 tracks, one side, 16 sectors of 270 bytes, the layout MAME's
// sorc_dsk.cpp reads. The records themselves carry their own track, sector and checksum; the shared FM transport
// keeps the 256-byte data fields so a disk can be analysed and shown in the disk panel like any other.

#include "devices/storage/floppy/formats/sorcerer/sorcerer_formats.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {

namespace {

constexpr int kTracks = 77;
constexpr int kSectors = 16;
constexpr int kRecordBytes = 270;
constexpr int kDataOffset = 13;  // the 256-byte data field inside the 270-byte record
constexpr int kDataBytes = 256;
constexpr int kHeaderBytes = 12;  // the 12 bytes the CP/M BIOS writes before the data (see below)
constexpr std::size_t kImageBytes = static_cast<std::size_t>(kTracks) * kSectors * kRecordBytes;

} // namespace

std::uint8_t sorcerer_sector_checksum(std::span<const std::uint8_t> record) {
  // CP/M's CBIOS sums the record with ADC, carrying from byte to byte, and sends that as the last byte:
  // seen in the disk's boot stub at &04C3 and in the BIOS write routine at &AF2E. The first byte (&FF) is
  // not summed.
  std::uint8_t sum = 0;
  std::uint8_t carry = 0;
  for (std::size_t i = 1; i < record.size() && i < kRecordBytes - 1; ++i) {
    const int total = record[i] + sum + carry;
    sum = static_cast<std::uint8_t>(total);
    carry = total > 0xFF ? 1 : 0;
  }
  return sum;
}

std::vector<std::uint8_t> sorcerer_sector_record(int track, int sector, std::span<const std::uint8_t> data) {
  std::vector<std::uint8_t> record(kRecordBytes, 0);
  record[0] = 0xFF;
  record[1] = static_cast<std::uint8_t>(track);
  record[2] = static_cast<std::uint8_t>(sector);
  std::copy_n(data.begin(), std::min<std::size_t>(data.size(), kDataBytes), record.begin() + kDataOffset);
  record[kRecordBytes - 1] = sorcerer_sector_checksum(record);
  return record;
}

bool is_sorcerer_disk(std::span<const std::uint8_t> d) {
  if (d.size() != kImageBytes) {
    return false;
  }
  // Every record starts with the &FF marker, its track and sector, and ten zeroes. The local cpm1 disk 1 has
  // one whole track of records overwritten, so require track 0's records intact and most of the rest; that
  // still keeps a random 332,640-byte file from being taken for a Sorcerer disk.
  int valid = 0;
  for (int track = 0; track < kTracks; ++track) {
    for (int sector = 0; sector < kSectors; ++sector) {
      const std::size_t at = (static_cast<std::size_t>(track) * kSectors + static_cast<std::size_t>(sector)) *
                             kRecordBytes;
      bool ok = d[at] == 0xFF && d[at + 1] == static_cast<std::uint8_t>(track) &&
                d[at + 2] == static_cast<std::uint8_t>(sector);
      for (std::size_t i = 3; ok && i < kHeaderBytes + 1; ++i) {
        ok = d[at + i] == 0;
      }
      if (!ok) {
        if (track == 0) {
          return false;
        }
        continue;
      }
      ++valid;
    }
  }
  return valid * 4 >= kTracks * kSectors * 3;
}

FluxDisk flux_from_sorcerer_disk(std::span<const std::uint8_t> d) {
  if (!is_sorcerer_disk(d)) {
    throw DiskFormatError("Not an Exidy Sorcerer disk: a 332,640-byte image of 77 tracks of 16 sectors is needed");
  }
  FluxDisk disk;
  disk.declare_geometry(kTracks, 1);
  for (int track = 0; track < kTracks; ++track) {
    std::vector<TrackSector> sectors;
    sectors.reserve(kSectors);
    for (int sector = 0; sector < kSectors; ++sector) {
      const std::size_t at = (static_cast<std::size_t>(track) * kSectors + static_cast<std::size_t>(sector)) *
                             kRecordBytes;
      TrackSector s;
      s.c = static_cast<std::uint8_t>(track);
      s.h = 0;
      s.r = static_cast<std::uint8_t>(sector);
      s.n = 1;  // 256 bytes
      s.data.assign(d.begin() + static_cast<std::ptrdiff_t>(at + kDataOffset),
                    d.begin() + static_cast<std::ptrdiff_t>(at + kDataOffset + kDataBytes));
      sectors.push_back(std::move(s));
    }
    disk.set_track(track, 0, fm_format::build_standard_track(std::move(sectors), 21));
  }
  return disk;
}

std::vector<std::uint8_t> sorcerer_disk_from_flux(const FluxDisk& disk) {
  std::vector<std::uint8_t> out(kImageBytes, 0);
  WeakBitRng rng(0);
  for (int track = 0; track < kTracks; ++track) {
    std::array<std::array<std::uint8_t, kDataBytes>, kSectors> data{};
    for (auto& sector : data) {
      sector.fill(0xE5);
    }
    if (const auto t = disk.track(track, 0)) {
      for (const auto& s : fm_format::decode_sectors(*t, rng)) {
        if (s.r < kSectors && s.has_data) {
          std::copy_n(s.data.begin(), std::min<std::size_t>(s.data.size(), kDataBytes),
                      data[s.r].begin());
        }
      }
    }
    for (int sector = 0; sector < kSectors; ++sector) {
      const std::size_t at = (static_cast<std::size_t>(track) * kSectors + static_cast<std::size_t>(sector)) *
                             kRecordBytes;
      const auto record = sorcerer_sector_record(track, sector, data[static_cast<std::size_t>(sector)]);
      std::copy(record.begin(), record.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
    }
  }
  return out;
}

} // namespace vitrine::devices

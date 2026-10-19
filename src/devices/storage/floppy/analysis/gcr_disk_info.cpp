// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1541's blocks as "Inside Commodore DOS" describes them: after a sync, a header ($08, checksum, sector,
// track, ID2, ID1) whose checksum is the XOR of the four bytes after it, and a data block ($07, 256 bytes, the
// XOR of those bytes). The BAM at track 18 sector 0: the directory's first block, the free sectors per track
// (byte 4 + 4 x (track - 1)), the disk's name at $90, its ID at $A2 and DOS type at $A5. Directory blocks hold
// eight 32-byte entries: the type at +2 (bits 0-2 DEL SEQ PRG USR REL, bit 6 locked, bit 7 closed), the name at
// +5 (16 bytes, padded with $A0) and the size in blocks at +$1E.

#include "devices/storage/floppy/analysis/gcr_disk_info.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <vector>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kMinTrackBits = 1000;

struct Block {
  int header_track = 0, sector = 0;
  std::uint8_t id1 = 0, id2 = 0;
  bool header_ok = true;
  bool has_data = false;
  bool data_ok = true;
};

// The blocks on a track, in the order they pass the head (each sync seen once, from the track's first bit).
std::vector<Block> read_blocks(const GcrDisk::Track& track) {
  std::vector<Block> blocks;
  const std::uint32_t n = track.bit_count;
  if (n < kMinTrackBits || track.bits.empty()) {
    return blocks;
  }
  const auto read = [&](std::uint32_t at, std::uint8_t* out, int count) {
    for (int i = 0; i < count; ++i) {
      std::uint8_t b = 0;
      for (int k = 0; k < 8; ++k) {
        b = static_cast<std::uint8_t>(b << 1 | (track.bit((at + static_cast<std::uint32_t>(i * 8 + k)) % n) ? 1 : 0));
      }
      out[i] = b;
    }
  };
  // start at the beginning of a sync (the first run of ten or more ones after a zero), so that every sync is
  // seen whole once, wherever the track's bits begin
  std::uint32_t zero = 0;
  while (zero < n && track.bit(zero)) {
    ++zero;
  }
  if (zero == n) {
    return blocks;  // all ones: no blocks
  }
  std::uint32_t start = zero;
  for (std::uint32_t k = 1, run = 0; k <= n; ++k) {
    const std::uint32_t i = (zero + k) % n;
    if (track.bit(i)) {
      if (++run == 10) {
        start = (i + n - 9) % n;
        break;
      }
    } else {
      run = 0;
    }
  }
  int ones = 0;
  bool awaiting_data = false;
  // once round for the headers; a little further for the data block of a header met just before the start
  const std::uint32_t data_reach = std::min<std::uint32_t>(n, 4000);
  for (std::uint32_t k = 0; k < n + data_reach; ++k) {
    const std::uint32_t i = (start + k) % n;
    if (track.bit(i)) {
      ++ones;
      continue;
    }
    const bool after_sync = ones >= 10;
    ones = 0;
    if (!after_sync) {
      continue;
    }
    std::uint8_t g[10], raw[8];
    read(i, g, 10);
    if (!gcr_decode5(g, raw) || !gcr_decode5(g + 5, raw + 4)) {
      continue;
    }
    if (raw[0] == 0x08) {
      if (k >= n) {
        break;  // round again: every header has been seen
      }
      Block b;
      b.sector = raw[2];
      b.header_track = raw[3];
      b.id2 = raw[4];
      b.id1 = raw[5];
      b.header_ok = raw[1] == (raw[2] ^ raw[3] ^ raw[4] ^ raw[5]);
      blocks.push_back(b);
      awaiting_data = true;
    } else if (raw[0] == 0x07 && awaiting_data) {
      std::uint8_t gb[325], data[260];
      read(i, gb, 325);
      bool ok = true;
      for (int q = 0; q < 65; ++q) {
        ok = gcr_decode5(gb + q * 5, data + q * 4) && ok;
      }
      std::uint8_t sum = 0;
      for (int q = 1; q <= 256; ++q) {
        sum ^= data[q];
      }
      blocks.back().has_data = true;
      blocks.back().data_ok = ok && sum == data[257];
      awaiting_data = false;
    }
  }
  return blocks;
}

// PETSCII as the panel's ASCII: letters and the printable range as they are, shifted letters as capitals.
std::string petscii(const std::uint8_t* p, int len) {
  std::string s;
  for (int i = 0; i < len; ++i) {
    const std::uint8_t c = p[i];
    if (c == 0xA0) {
      break;  // the padding
    }
    if (c >= 0x20 && c <= 0x5F) {
      s += static_cast<char>(c);
    } else if (c >= 0xC1 && c <= 0xDA) {
      s += static_cast<char>(c - 0x80);
    } else {
      s += '?';
    }
  }
  return s;
}

int sector_index(int track, int sector) {
  int n = 0;
  for (int t = 1; t < track; ++t) {
    n += gcr_sectors(t);
  }
  return n + sector;
}

} // namespace

emu::DiskInfo::Report gcr_disk_report(const GcrDisk& disk, std::string name) {
  emu::DiskInfo::Report out;
  out.name = std::move(name);
  out.sides = 1;
  out.layout = "17 to 21 sectors of 256 bytes (four speed zones)";

  std::vector<std::string> notes;
  int half_tracks = 0, bad_checksums = 0, odd_tracks = 0, last_track = 0;
  std::set<std::pair<int, int>> ids;
  for (int h = 0; h < GcrDisk::kHalfTracks; ++h) {
    const int t = h / 2 + 1;
    const bool half = (h & 1) != 0;
    const auto& track = disk.tracks[static_cast<std::size_t>(h)];
    const auto blocks = read_blocks(track);
    if (half && blocks.empty()) {
      continue;  // an empty half-track is the norm, and isn't listed
    }
    if (!half && t > 35 && blocks.empty()) {
      continue;  // nothing past track 35
    }
    emu::DiskInfo::Track out_track;
    out_track.cylinder = t - 1;
    out_track.present = track.bit_count >= kMinTrackBits;
    bool flagged = half || t > 35;
    for (const auto& b : blocks) {
      emu::DiskInfo::Sector s;
      s.c = static_cast<std::uint8_t>(b.header_track);
      s.h = 0;
      s.r = static_cast<std::uint8_t>(b.sector);
      s.n = 1;
      s.bytes = b.has_data ? 256 : 0;
      s.id_crc_error = !b.header_ok;
      s.data_crc_error = b.has_data && !b.data_ok;
      s.no_data = !b.has_data;
      if (s.id_crc_error || s.data_crc_error || s.no_data || b.header_track != t || b.sector >= gcr_sectors(t)) {
        flagged = true;
      }
      if (s.id_crc_error || s.data_crc_error) {
        ++bad_checksums;
      }
      ids.insert({b.id1, b.id2});
      out_track.sectors.push_back(s);
    }
    if (!half && t <= 35 && static_cast<int>(blocks.size()) != gcr_sectors(t)) {
      flagged = true;
      ++odd_tracks;
    }
    if (!blocks.empty()) {
      last_track = std::max(last_track, t);
    }
    if (half) {
      ++half_tracks;
    }
    out_track.unusual = flagged;
    out.tracks.push_back(std::move(out_track));
  }
  out.cylinders = std::max(35, last_track);

  // CBM DOS: the BAM and the directory, read from the sectors as the drive decodes them
  const auto image = to_d64(disk);
  const auto sector = [&](int t, int s) -> const std::uint8_t* {
    if (t < 1 || t > 40 || s < 0 || s >= gcr_sectors(t)) {
      return nullptr;
    }
    const auto at = static_cast<std::size_t>(sector_index(t, s)) * 256;
    return at + 256 <= image.size() ? image.data() + at : nullptr;
  };
  if (const auto* bam = sector(18, 0); bam != nullptr && bam[2] == 0x41) {
    out.filesystem = bam[0xA5] == '2' && bam[0xA6] == 'A' ? "CBM DOS 2.6" : "CBM DOS";
    out.label = petscii(bam + 0x90, 16) + ", " + petscii(bam + 0xA2, 2);
    int free = 0;
    for (int t = 1; t <= 35; ++t) {
      if (t != 18) {
        free += bam[4 + 4 * (t - 1)];
      }
    }
    out.free_bytes = free * 254;
    static constexpr std::array<const char*, 8> kTypes = {"DEL", "SEQ", "PRG", "USR", "REL", "???", "???", "???"};
    int t = bam[0], s = bam[1];
    std::set<std::pair<int, int>> seen;
    while (t != 0 && seen.insert({t, s}).second) {
      const auto* dir = sector(t, s);
      if (dir == nullptr) {
        break;
      }
      for (int e = 0; e < 8; ++e) {
        const auto* entry = dir + e * 32;
        const std::uint8_t type = entry[2];
        if (type == 0) {
          continue;  // scratched or unused
        }
        emu::DiskInfo::File f;
        f.name = petscii(entry + 5, 16);
        const int blocks = entry[0x1E] | entry[0x1F] << 8;
        f.size = blocks * 254;
        f.detail = std::string(kTypes[type & 7]) + ((type & 0x80) == 0 ? "*" : "") + ((type & 0x40) != 0 ? "<" : "") + ", " +
                   std::to_string(blocks) + (blocks == 1 ? " block" : " blocks");
        out.files.push_back(std::move(f));
      }
      t = dir[0];
      s = dir[1];
    }
    // a header whose ID isn't the BAM's: a protection's mark (or another disk's sectors)
    const std::pair<int, int> bam_id{bam[0xA2], bam[0xA3]};
    if (std::any_of(ids.begin(), ids.end(), [&](const auto& id) { return id != bam_id; })) {
      notes.push_back("sector IDs that differ from the BAM's");
    }
  }

  if (half_tracks != 0) {
    notes.push_back(std::to_string(half_tracks) + (half_tracks == 1 ? " half-track" : " half-tracks") + " with data");
  }
  if (last_track > 35) {
    notes.push_back("data on tracks past 35 (to " + std::to_string(last_track) + ")");
  }
  if (odd_tracks != 0) {
    notes.push_back(std::to_string(odd_tracks) + (odd_tracks == 1 ? " track" : " tracks") +
                    " without the DOS's sector count");
  }
  if (bad_checksums != 0) {
    notes.push_back(std::to_string(bad_checksums) + (bad_checksums == 1 ? " bad checksum" : " bad checksums"));
  }
  for (std::size_t i = 0; i < notes.size(); ++i) {
    out.protection += (i == 0 ? "" : "; ") + notes[i];
  }
  return out;
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CPC/+3 .dsk ("MV - CPC") and extended .dsk ("EXTENDED"): a disk header, then per track a
// Track-Info block (sector IDs with their FDC status bytes) and the sector data. Extended images
// give each sector's stored size, so several stored copies of a sector mean a weak sector.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace vitrine::devices {

namespace {

bool match(std::span<const std::uint8_t> d, std::size_t at, std::string_view ascii) {
  return at + ascii.size() <= d.size() && std::memcmp(d.data() + at, ascii.data(), ascii.size()) == 0;
}

bool contains_ascii(std::span<const std::uint8_t> d, std::string_view s) {
  if (s.empty() || d.size() < s.size()) {
    return false;
  }
  for (std::size_t i = 0; i + s.size() <= d.size(); ++i) {
    if (std::memcmp(d.data() + i, s.data(), s.size()) == 0) {
      return true;
    }
  }
  return false;
}

} // namespace

namespace disk_protection {

bool is_speedlock(int sector_count, std::span<const std::uint8_t> first_sector) {
  return sector_count == 9 && contains_ascii(first_sector, "SPEEDLOCK");
}

std::pair<int, int> speedlock_weak_region(std::span<const std::uint8_t> data) {
  bool start_filler = true;
  for (std::size_t i = 0; i < 250 && i + 1 < data.size(); ++i) {
    if (data[i] != data[i + 1]) {
      start_filler = false;
      break;
    }
  }
  return start_filler ? std::pair{0x150, 0x20} : std::pair{0, static_cast<int>(std::min<std::size_t>(0x200, data.size()))};
}

} // namespace disk_protection

bool is_cpc_dsk(std::span<const std::uint8_t> d) {
  return d.size() >= 0x100 && (match(d, 0, "MV - CPC") || match(d, 0, "EXTENDED"));
}

ParsedDsk parse_cpc_dsk(std::span<const std::uint8_t> d) {
  if (!is_cpc_dsk(d)) {
    throw DiskFormatError("this is not a DSK image");
  }
  ParsedDsk disk;
  disk.extended = match(d, 0, "EXTENDED");
  disk.track_count = d[0x30];
  disk.side_count = d[0x31] == 0 ? 1 : d[0x31];
  const int std_track_size = d[0x32] | (d[0x33] << 8);
  const int entries = disk.track_count * disk.side_count;
  std::size_t offset = 0x100;
  for (int i = 0; i < entries; ++i) {
    const auto entry = static_cast<std::size_t>(0x34 + i);
    const int track_size = disk.extended ? (entry < d.size() ? d[entry] * 256 : 0) : std_track_size;
    if (disk.extended && track_size == 0) {
      continue;  // unformatted: no Track-Info, no data
    }
    if (offset + 0x100 > d.size()) {
      break;
    }
    if (!match(d, offset, "Track-Info")) {
      offset += static_cast<std::size_t>(track_size);
      continue;
    }
    ParsedDsk::Track pt;
    pt.cylinder = d[offset + 0x10];
    // A single-sided image keeps every track on side 0 (a double-sided disk split into two images
    // still has side 1 in the second one's headers, which a single head would never see).
    pt.side = disk.side_count <= 1 ? 0 : d[offset + 0x11];
    pt.gap3 = d[offset + 0x16];
    const int sectors = d[offset + 0x15];
    const std::size_t info = offset + 0x18;
    std::size_t data_pos = offset + 0x100;
    for (int s = 0; s < sectors; ++s) {
      const std::size_t p = info + static_cast<std::size_t>(s) * 8;
      if (p + 8 > d.size()) {
        break;
      }
      TrackSector ts;
      ts.c = d[p];
      ts.h = d[p + 1];
      ts.r = d[p + 2];
      ts.n = d[p + 3];
      const std::uint8_t st1 = d[p + 4], st2 = d[p + 5];
      const int declared = 128 << (ts.n & 7);
      int actual = disk.extended ? (d[p + 6] | (d[p + 7] << 8)) : declared;
      // no data mark (MA), and none stored: an ID alone, as edsk_from_flux writes it
      ts.no_data = disk.extended && actual == 0 && (st1 & 0x01) != 0;
      if (ts.no_data) {
        ts.id_crc_error = (st1 & 0x20) != 0; // DE can only be the ID's
        pt.sectors.push_back(std::move(ts));
        continue;
      }
      if (actual == 0) {
        actual = declared;
      }
      std::vector<std::uint8_t> raw(static_cast<std::size_t>(actual));
      if (data_pos < d.size()) {
        const auto avail = std::min<std::size_t>(raw.size(), d.size() - data_pos);
        std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(data_pos), avail, raw.begin());
      }
      data_pos += static_cast<std::size_t>(actual);
      // The image's FDC status bytes become the conditions on the flux.
      ts.deleted = (st2 & 0x40) != 0;                               // CM: deleted data mark
      ts.data_crc_error = (st2 & 0x20) != 0;                        // DD: data CRC error
      ts.id_crc_error = (st1 & 0x20) != 0 && (st2 & 0x20) == 0;     // DE without DD: ID CRC error
      if (actual > declared && declared > 0 && actual % declared == 0) {
        // several stored copies: a weak sector, its differing bytes become weak cells
        for (int c = 0; c < actual / declared; ++c) {
          ts.weak_copies.emplace_back(raw.begin() + c * declared, raw.begin() + (c + 1) * declared);
        }
        ts.data = ts.weak_copies[0];
      } else {
        ts.data.assign(static_cast<std::size_t>(declared), 0);
        std::copy_n(raw.begin(), std::min(raw.size(), ts.data.size()), ts.data.begin());
      }
      pt.sectors.push_back(std::move(ts));
    }
    disk.tracks.push_back(std::move(pt));
    offset += static_cast<std::size_t>(track_size);
  }
  return disk;
}

void apply_speedlock_weak_synthesis(ParsedDsk& disk) {
  const auto t0 = std::find_if(disk.tracks.begin(), disk.tracks.end(), [](const auto& t) { return t.cylinder == 0 && t.side == 0; });
  if (t0 == disk.tracks.end() || t0->sectors.size() != 9) {
    return;
  }
  if (!disk_protection::is_speedlock(9, t0->sectors[0].data)) {
    return;
  }
  auto& weak = t0->sectors[1];  // the weak sector is the second (id 2)
  // Only when the dump shows its data CRC error: some titles with the loader keep real data there.
  if (!weak.weak_copies.empty() || !weak.data_crc_error) {
    return;
  }
  const auto size = static_cast<std::size_t>(weak.size_bytes());
  std::vector<std::uint8_t> copy0(size);
  std::copy_n(weak.data.begin(), std::min(size, weak.data.size()), copy0.begin());
  auto copy1 = copy0;
  auto copy2 = copy0;
  const auto [offset, length] = disk_protection::speedlock_weak_region(copy0);
  for (int i = offset; i < offset + length && i < static_cast<int>(size); ++i) {
    const auto idx = static_cast<std::size_t>(i);
    copy1[idx] = static_cast<std::uint8_t>(copy0[idx] ^ 0xFF);
    copy2[idx] = static_cast<std::uint8_t>(copy0[idx] + 0x55);
  }
  weak.weak_copies = {std::move(copy0), std::move(copy1), std::move(copy2)};
}

FluxDisk flux_from_cpc_dsk(std::span<const std::uint8_t> d) {
  auto parsed = parse_cpc_dsk(d);
  apply_speedlock_weak_synthesis(parsed);
  FluxDisk disk;
  for (const auto& t : parsed.tracks) {
    disk.set_track(t.cylinder, t.side, mfm_format::build_standard_track(t.sectors, t.gap3 == 0 ? 78 : t.gap3));
  }
  // Unformatted tracks (size 0 in an EDSK's table) still count: a blank disc is a disc.
  disk.declare_geometry(parsed.track_count, parsed.side_count);
  return disk;
}

std::vector<std::uint8_t> edsk_from_flux(const FluxDisk& disk) {
  const int cylinders = disk.cylinders(), sides = std::max(1, disk.sides());
  std::vector<std::uint8_t> out(256, 0);
  const std::string_view signature = "EXTENDED CPC DSK File\r\nDisk-Info\r\n";
  std::memcpy(out.data(), signature.data(), signature.size());
  std::memcpy(out.data() + 0x22, "Vitrine       ", 14);
  out[0x30] = static_cast<std::uint8_t>(cylinders);
  out[0x31] = static_cast<std::uint8_t>(sides);
  WeakBitRng rng;
  for (int c = 0; c < cylinders; ++c) {
    for (int h = 0; h < sides; ++h) {
      const auto track = disk.track(c, h);
      if (!track) {
        continue;  // unformatted: a size of 0 in the table
      }
      auto sectors = mfm_format::to_track_sectors(*track, rng);
      WeakBitRng for_ids; // its own, so that the weak sectors' copies don't depend on it
      const auto lone = mfm_format::lone_ids(*track, for_ids);
      for (std::size_t i = 0; i < lone.size(); ++i) { // which the decoder leaves out
        TrackSector s;
        s.c = lone[i].sector.c;
        s.h = lone[i].sector.h;
        s.r = lone[i].sector.r;
        s.n = lone[i].sector.n;
        s.id_crc_error = !lone[i].sector.id_crc_ok;
        s.no_data = true;
        sectors.insert(sectors.begin() + static_cast<std::ptrdiff_t>(std::min(sectors.size(), lone[i].before + i)),
                       std::move(s));
      }
      if (sectors.size() > 29) {
        sectors.resize(29);  // (all a track information block has room for)
      }
      std::vector<std::uint8_t> block(256, 0);
      std::memcpy(block.data(), "Track-Info\r\n", 12);
      block[0x10] = static_cast<std::uint8_t>(c);
      block[0x11] = static_cast<std::uint8_t>(h);
      block[0x14] = sectors.empty() ? 2 : sectors.front().n;
      block[0x15] = static_cast<std::uint8_t>(sectors.size());
      block[0x16] = 0x4E;  // gap 3
      block[0x17] = 0xE5;  // filler
      std::vector<std::uint8_t> data;
      for (std::size_t i = 0; i < sectors.size(); ++i) {
        const auto& s = sectors[i];
        std::uint8_t st1 = 0, st2 = 0;
        if (s.no_data) {
          st1 |= 0x01;  // MA: no data address mark
          st2 |= 0x01;  // MD
        }
        if (s.id_crc_error) {
          st1 |= 0x20;  // DE (in the ID)
        }
        if (s.data_crc_error) {
          st1 |= 0x20;  // DE
          st2 |= 0x20;  // DD (in the data)
        }
        if (s.deleted) {
          st2 |= 0x40;  // CM: deleted data
        }
        std::vector<std::uint8_t> stored;
        if (!s.no_data) {
          if (s.weak_copies.size() > 1) {
            for (const auto& copy : s.weak_copies) {
              stored.insert(stored.end(), copy.begin(), copy.end());
            }
          } else {
            stored = s.data;
          }
        }
        auto* e = block.data() + 0x18 + i * 8;
        e[0] = s.c;
        e[1] = s.h;
        e[2] = s.r;
        e[3] = s.n;
        e[4] = st1;
        e[5] = st2;
        e[6] = static_cast<std::uint8_t>(stored.size() & 0xFF);
        e[7] = static_cast<std::uint8_t>(stored.size() >> 8);
        data.insert(data.end(), stored.begin(), stored.end());
      }
      block.insert(block.end(), data.begin(), data.end());
      block.resize((block.size() + 255) / 256 * 256, 0);
      out[0x34 + static_cast<std::size_t>(c * sides + h)] = static_cast<std::uint8_t>(block.size() / 256);
      out.insert(out.end(), block.begin(), block.end());
    }
  }
  return out;
}

} // namespace vitrine::devices

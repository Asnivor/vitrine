// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// SuperCard Pro (.scp) flux images: flux-reversal timings (16-bit big-endian, in 25 ns ticks times
// the resolution) per revolution. Every revolution is decoded; the one with the most clean sectors
// becomes the track, and the others reveal weak bits - bytes of a sector that fails its CRC and reads
// differently from one revolution to the next are marked weak, which is how copy protection's
// unstable sectors come back. Sectors that read cleanly are left alone, so decoding jitter cannot
// spoil them.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <map>

namespace vitrine::devices {

namespace {

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t o) {
  return static_cast<std::uint32_t>(d[o] | (d[o + 1] << 8) | (d[o + 2] << 16)) | (static_cast<std::uint32_t>(d[o + 3]) << 24);
}

struct Revolution {
  std::vector<std::uint8_t> packed;
  std::vector<std::uint32_t> timing;
  int cells = 0;
  std::vector<SectorLocation> sectors;
};

// One revolution's flux as cells; empty if the revolution is missing.
Revolution decode_revolution(std::span<const std::uint8_t> d, std::size_t tdh, int rev, std::int64_t tick_ns) {
  Revolution r;
  // after the 4-byte "TRK" + track header, a triplet per revolution: index time, flux count, data offset
  const std::size_t triplet = tdh + 4 + static_cast<std::size_t>(rev) * 12;
  if (triplet + 12 > d.size()) {
    return r;
  }
  const std::size_t count = le32(d, triplet + 4);
  const std::size_t offset = le32(d, triplet + 8);  // from the start of the track header
  if (count == 0 || tdh + offset >= d.size()) {
    return r;
  }
  std::vector<std::int64_t> flux;
  flux.reserve(std::min(count, d.size() / 2));
  std::int64_t carry = 0;
  std::size_t p = tdh + offset;
  for (std::size_t i = 0; i < count && p + 2 <= d.size(); ++i, p += 2) {
    const int v = (d[p] << 8) | d[p + 1];
    if (v == 0) {  // overflow: adds to the next interval
      carry += 65536;
      continue;
    }
    flux.push_back((carry + v) * tick_ns);
    carry = 0;
  }
  r.packed = flux_to_cells(flux, nominal_cell_time(flux), r.cells, &r.timing);
  if (r.cells > 0) {
    WeakBitRng rng;
    r.sectors = mfm_format::decode_sector_locations(MfmTrack(r.packed, r.cells), rng);
  }
  return r;
}

bool clean(const Revolution& r) {
  return std::ranges::all_of(r.sectors,
                             [](const SectorLocation& loc) { return loc.sector.id_crc_ok && loc.sector.data_crc_ok; });
}

// Bytes of the base revolution's not-cleanly-read sectors that differ across revolutions, as weak
// cells. Empty if nothing is weak.
std::vector<std::uint8_t> weak_mask(const std::vector<Revolution>& revs, std::size_t base, int base_cells) {
  const auto& base_locs = revs[base].sectors;
  if (base_locs.empty()) {
    return {};
  }
  std::map<std::uint8_t, std::vector<const std::vector<std::uint8_t>*>> copies;
  for (const auto& r : revs) {
    for (const auto& loc : r.sectors) {
      copies[loc.sector.r].push_back(&loc.sector.data);
    }
  }
  std::vector<bool> weak(static_cast<std::size_t>(base_cells));
  bool any = false;
  for (const auto& loc : base_locs) {
    if (loc.sector.data_crc_ok) {
      continue;  // a solid read stays solid
    }
    const auto it = copies.find(loc.sector.r);
    if (it == copies.end() || it->second.size() < 2) {
      continue;
    }
    const auto& b0 = loc.sector.data;
    for (int j = 0; j < loc.sector.size_bytes(); ++j) {
      // Stop at the end of the track rather than wrap: an oversized protection sector declares more
      // data than fits, and wrapping would make its own address mark weak.
      const int cell_base = loc.data_start_cell + j * 16;
      if (cell_base + 16 > base_cells) {
        break;
      }
      const auto at = static_cast<std::size_t>(j);
      const std::uint8_t v0 = at < b0.size() ? b0[at] : 0;
      bool differs = false;
      for (const auto* c : it->second) {
        if ((at < c->size() ? (*c)[at] : 0) != v0) {
          differs = true;
          break;
        }
      }
      if (differs) {
        for (int k = 0; k < 16; ++k) {
          weak[static_cast<std::size_t>(cell_base + k)] = true;
        }
        any = true;
      }
    }
  }
  if (!any) {
    return {};
  }
  std::vector<std::uint8_t> mask((weak.size() + 7) >> 3);
  for (std::size_t i = 0; i < weak.size(); ++i) {
    if (weak[i]) {
      mask[i >> 3] |= static_cast<std::uint8_t>(1 << (i & 7));
    }
  }
  return mask;
}

} // namespace

bool is_scp(std::span<const std::uint8_t> d) { return d.size() >= 16 && d[0] == 'S' && d[1] == 'C' && d[2] == 'P'; }

FluxDisk flux_from_scp(std::span<const std::uint8_t> d) {
  if (!is_scp(d)) {
    throw DiskFormatError("not an SCP image");
  }
  if ((d[0x08] & 0x40) != 0) {
    throw DiskFormatError("SCP extended mode is not supported");
  }
  const int start_track = d[0x06];
  const int end_track = d[0x07];
  const int head_mode = d[0x0A];  // 0 both, 1 side 0 only, 2 side 1 only
  const std::int64_t tick_ns = 25LL * (d[0x0B] + 1);
  const int revs = std::max<int>(d[0x05], 1);

  FluxDisk disk;
  for (int t = start_track; t <= end_track; ++t) {
    const std::size_t entry = 0x10 + static_cast<std::size_t>(t) * 4;
    if (entry + 4 > d.size()) {
      break;
    }
    const std::size_t tdh = le32(d, entry);
    if (tdh == 0 || tdh + 16 > d.size() || d[tdh] != 'T' || d[tdh + 1] != 'R' || d[tdh + 2] != 'K') {
      continue;
    }
    std::vector<Revolution> decoded;
    for (int rev = 0; rev < revs; ++rev) {
      decoded.push_back(decode_revolution(d, tdh, rev, tick_ns));
      // Two revolutions that agree, with nothing unreadable, leave nothing for the others to add.
      if (rev == 1 && decoded[0].cells > 0 && decoded[0].sectors.size() == decoded[1].sectors.size() &&
          clean(decoded[0]) && clean(decoded[1])) {
        break;
      }
    }
    // the revolution with the most clean sectors; the first wins ties
    int base = -1;
    int best_good = -1;
    for (int rev = 0; rev < static_cast<int>(decoded.size()); ++rev) {
      if (decoded[static_cast<std::size_t>(rev)].cells == 0) {
        continue;
      }
      int good = 0;
      for (const auto& loc : decoded[static_cast<std::size_t>(rev)].sectors) {
        good += loc.sector.id_crc_ok && loc.sector.data_crc_ok ? 1 : 0;
      }
      if (good > best_good) {
        best_good = good;
        base = rev;
      }
    }
    if (base < 0) {
      continue;
    }
    auto& chosen = decoded[static_cast<std::size_t>(base)];
    auto weak = revs > 1 ? weak_mask(decoded, static_cast<std::size_t>(base), chosen.cells) : std::vector<std::uint8_t>{};
    // Track slots are physical (cylinder * 2 + head) even for a single-sided image; the head mode
    // only says which head a single-sided image's slots belong to.
    const int head = head_mode == 1 ? 0 : head_mode == 2 ? 1 : (t & 1);
    disk.set_track(t >> 1, head,
                   std::make_shared<const MfmTrack>(std::move(chosen.packed), chosen.cells, std::move(weak),
                                                    std::move(chosen.timing)));
  }
  return disk;
}

} // namespace vitrine::devices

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
  std::shared_ptr<const MfmTrack> track;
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
    r.track = std::make_shared<const MfmTrack>(r.packed, r.cells, std::vector<std::uint8_t>{}, r.timing);
    WeakBitRng rng;
    r.sectors = mfm_format::decode_sector_locations(*r.track, rng);
  }
  return r;
}

bool clean(const Revolution& r) {
  return std::ranges::all_of(r.sectors,
                             [](const SectorLocation& loc) { return loc.sector.id_crc_ok && loc.sector.data_crc_ok; });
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
      if (rev == 1 && !decoded[0].sectors.empty() && decoded[0].sectors.size() == decoded[1].sectors.size() &&
          clean(decoded[0]) && clean(decoded[1])) {
        break;
      }
    }
    std::vector<std::shared_ptr<const MfmTrack>> tracks;
    tracks.reserve(decoded.size());
    for (const auto& revolution : decoded) {
      tracks.push_back(revolution.track);
    }
    const auto base = best_revolution(tracks);
    if (base == tracks.size()) {
      continue;
    }
    auto& chosen = decoded[base];
    auto weak = revs > 1 ? weak_sector_mask(tracks, base) : std::vector<std::uint8_t>{};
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

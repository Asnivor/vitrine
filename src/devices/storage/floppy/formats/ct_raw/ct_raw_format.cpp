// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// SPS CT Raw: the CAPS container holding the sampled cell stream itself (TRCK/DATA pairs), as KryoFlux
// produces for copy-protected preservation dumps. A TRCK body is four big-endian words: track type,
// cylinder, head and the data key of its DATA record. A DATA body is size, bit size, CRC and data key,
// followed by `size` bytes of payload outside the record length: a density block and a track block,
// each length-prefixed. The track block, despite its PACK header, is not compressed: a revolution
// count, each revolution's length, revolution 0 as raw MFM bytes (MSB first), then the others
// delta-encoded against it.
//
// Weak cells are inferred from the extra revolutions: a cell that reads differently between them is
// fuzzy. Revolutions differ in length, so they are compared run by run between sync marks, where the
// drift is well under a cell. A mask covering more than a tenth of the track means the alignment
// failed and is dropped, because noise in place of the sync marks would leave nothing readable.

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr int kCellsPerByte = 8;

std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t o) {
  return (static_cast<std::uint32_t>(d[o]) << 24) | (static_cast<std::uint32_t>(d[o + 1]) << 16) |
         (static_cast<std::uint32_t>(d[o + 2]) << 8) | d[o + 3];
}

std::vector<bool> to_cells(std::span<const std::uint8_t> d, std::size_t offset, std::size_t count) {
  std::vector<bool> cells(count * kCellsPerByte);
  for (std::size_t i = 0; i < count; ++i) {
    for (int bit = 0; bit < kCellsPerByte; ++bit) {
      cells[i * kCellsPerByte + static_cast<std::size_t>(bit)] = ((d[offset + i] >> (7 - bit)) & 1) != 0;
    }
  }
  return cells;
}

std::vector<std::uint8_t> pack(const std::vector<bool>& cells) {
  std::vector<std::uint8_t> out((cells.size() + 7) / 8);
  for (std::size_t i = 0; i < cells.size(); ++i) {
    if (cells[i]) {
      out[i >> 3] |= static_cast<std::uint8_t>(1 << (i & 7));
    }
  }
  return out;
}

// Every A1 sync mark (an MFM byte with a missing clock bit, which ordinary data cannot contain).
std::vector<std::size_t> sync_marks(const std::vector<bool>& cells) {
  std::vector<std::size_t> marks;
  unsigned window = 0;
  for (std::size_t i = 0; i < cells.size(); ++i) {
    window = ((window << 1) | (cells[i] ? 1u : 0u)) & 0xFFFFu;
    if (i >= 15 && window == MfmTrackWriter::kSyncA1) {
      marks.push_back(i - 15);
    }
  }
  return marks;
}

// A later revolution from its delta encoding: a copy block takes a run of revolution 0 at a byte
// offset with an optional sub-byte shift; a literal block carries its own MFM bytes.
std::vector<bool> decode_delta(std::span<const std::uint8_t> d, std::size_t& p, std::size_t limit, const std::vector<bool>& rev0,
                               std::size_t cell_count) {
  std::vector<bool> cells(cell_count);
  std::size_t at = 0;
  while (at < cell_count && p < limit) {
    const int token = d[p++];
    if ((token & 0x80) != 0) {
      if (p + 3 > limit) {
        break;
      }
      const int shift = (token >> 4) & 7;
      const std::size_t size = static_cast<std::size_t>(((token & 0x0F) << 8) | d[p++]) * kCellsPerByte;
      const std::size_t src = static_cast<std::size_t>((d[p] << 8) | d[p + 1]) * kCellsPerByte +
                              static_cast<std::size_t>(shift != 0 ? kCellsPerByte - shift : 0);
      p += 2;
      for (std::size_t i = 0; i < size && at < cell_count; ++i, ++at) {
        const std::size_t from = src + i;
        cells[at] = from < rev0.size() && rev0[from];
      }
    } else {
      if (p >= limit) {
        break;
      }
      const std::size_t size = static_cast<std::size_t>((token << 8) | d[p++]);
      for (std::size_t i = 0; i < size && p < limit && at < cell_count; ++i) {
        const std::uint8_t value = d[p++];
        for (int bit = 0; bit < kCellsPerByte && at < cell_count; ++bit, ++at) {
          cells[at] = ((value >> (7 - bit)) & 1) != 0;
        }
      }
    }
  }
  return cells;
}

// How far a mark may sit from where the previous pair puts it: revolutions differ in length by a few
// hundred cells at most, and that spread over the whole track.
constexpr std::ptrdiff_t kMaxDriftCells = 2048;

std::vector<std::uint8_t> infer_weak(std::span<const std::uint8_t> d, std::size_t& p, std::size_t limit, const std::vector<bool>& rev0,
                                     const std::vector<std::size_t>& rev_sizes) {
  const auto anchors0 = sync_marks(rev0);
  if (anchors0.empty()) {
    return {};
  }
  std::vector<bool> differs(rev0.size());
  int compared = 0;
  for (std::size_t rev = 1; rev < rev_sizes.size(); ++rev) {
    if (rev_sizes[rev] == 0) {
      break;
    }
    const auto cells = decode_delta(d, p, limit, rev0, rev_sizes[rev] * kCellsPerByte);
    // Each of revolution 0's marks paired with the same mark in this one: the next whose sync and the
    // byte after it read the same, near where the last pair puts it. A stray sync in either (noise
    // where the index fell, say) is passed over, not allowed to shift every pair after it: paired by
    // count, one stray made an ID field look weak and its track unreadable (Chase HQ's track 9).
    const auto anchors = sync_marks(cells);
    const auto same_mark = [&](std::size_t a, std::size_t b) {
      for (std::size_t i = 0; i < 2 * kCellsPerByte * 2; ++i) {
        if (a + i >= rev0.size() || b + i >= cells.size() || rev0[a + i] != cells[b + i]) {
          return false;
        }
      }
      return true;
    };
    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    std::size_t next = 0;
    std::optional<std::ptrdiff_t> drift;
    for (const auto a : anchors0) {
      for (std::size_t j = next; j < anchors.size(); ++j) {
        const auto offset = static_cast<std::ptrdiff_t>(anchors[j]) - static_cast<std::ptrdiff_t>(a);
        if (drift && std::abs(offset - *drift) > kMaxDriftCells) {
          if (offset > *drift) {
            break;  // past where this mark could be
          }
          continue;
        }
        if (same_mark(a, anchors[j])) {
          pairs.emplace_back(a, anchors[j]);
          drift = offset;
          next = j + 1;
          break;
        }
      }
    }
    if (pairs.empty()) {
      continue;
    }
    for (std::size_t k = 0; k < pairs.size(); ++k) {
      const auto [a, b] = pairs[k];
      const std::size_t a_end = k + 1 < pairs.size() ? pairs[k + 1].first : rev0.size();
      const std::size_t b_end = k + 1 < pairs.size() ? pairs[k + 1].second : cells.size();
      const std::size_t n = std::min(a_end - a, b_end - b);
      for (std::size_t i = 0; i < n; ++i) {
        if (rev0[a + i] != cells[b + i]) {
          differs[a + i] = true;
        }
      }
    }
    ++compared;
  }
  if (compared == 0) {
    return {};
  }
  std::size_t weak = 0;
  for (const bool b : differs) {
    weak += b ? 1 : 0;
  }
  if (weak == 0 || weak > rev0.size() / 10) {
    return {};
  }
  return pack(differs);
}

std::shared_ptr<const MfmTrack> decode_track(std::span<const std::uint8_t> d, std::size_t offset, std::size_t length) {
  if (length < 8 || offset > d.size() || length > d.size() - offset) {
    return nullptr;
  }
  const std::size_t density_size = be32(d, offset);
  const std::size_t track_size = be32(d, offset + 4);
  const std::size_t track_at = offset + 8 + density_size;
  if (track_size < 24 || track_at + track_size > offset + length) {
    return nullptr;
  }
  // The density block (PACK-compressed cell timings) is not needed: skipped.
  std::size_t p = track_at + 24;  // past the PACK header
  if (p >= d.size()) {
    return nullptr;
  }
  const int revolutions = d[p++];
  if (revolutions < 1) {
    return nullptr;
  }
  std::vector<std::size_t> sizes(static_cast<std::size_t>(revolutions));
  for (auto& s : sizes) {
    if (p + 2 > d.size()) {
      return nullptr;
    }
    s = static_cast<std::size_t>((d[p] << 8) | d[p + 1]);
    p += 2;
  }
  if (sizes[0] == 0 || p + sizes[0] > d.size()) {
    return nullptr;
  }
  const auto rev0 = to_cells(d, p, sizes[0]);
  p += sizes[0];
  auto weak = infer_weak(d, p, track_at + track_size, rev0, sizes);
  return std::make_shared<const MfmTrack>(pack(rev0), static_cast<int>(rev0.size()), std::move(weak));
}

} // namespace

bool is_ct_raw(std::span<const std::uint8_t> d) { return caps_has_record(d, "TRCK"); }

FluxDisk flux_from_ct_raw(std::span<const std::uint8_t> d) {
  if (!is_ct_raw(d)) {
    throw DiskFormatError("not a CT Raw image");
  }
  std::map<std::uint32_t, std::pair<std::size_t, std::size_t>> payloads;  // data key -> offset, length
  struct TrackRecord {
    int cylinder, head;
    std::uint32_t key;
  };
  std::vector<TrackRecord> tracks;
  std::size_t pos = 0;
  while (pos + 12 <= d.size()) {
    const std::size_t length = be32(d, pos + 4);
    if (length < 12 || pos + length > d.size()) {
      break;
    }
    const std::size_t body = pos + 12;
    std::size_t advance = length;
    if (d[pos] == 'T' && d[pos + 1] == 'R' && d[pos + 2] == 'C' && d[pos + 3] == 'K' && body + 16 <= d.size()) {
      tracks.push_back({static_cast<int>(be32(d, body + 4)), static_cast<int>(be32(d, body + 8)), be32(d, body + 12)});
    } else if (d[pos] == 'D' && d[pos + 1] == 'A' && d[pos + 2] == 'T' && d[pos + 3] == 'A' && body + 16 <= d.size()) {
      const std::size_t size = be32(d, body);
      const std::size_t payload = body + 16;
      if (size > 0 && payload + size <= d.size()) {
        payloads[be32(d, body + 12)] = {payload, size};
      }
      // the payload follows the record, outside its length
      if (pos + length + size > d.size()) {
        break;
      }
      advance += size;
    }
    pos += advance;
  }

  FluxDisk disk;
  for (const auto& t : tracks) {
    const auto it = payloads.find(t.key);
    if (it == payloads.end()) {
      continue;
    }
    if (auto track = decode_track(d, it->second.first, it->second.second)) {
      disk.set_track(t.cylinder, t.head, std::move(track));
    }
  }
  return disk;
}

} // namespace vitrine::devices

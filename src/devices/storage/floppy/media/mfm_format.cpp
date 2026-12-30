// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <unordered_set>

namespace vitrine::devices::mfm_format {

namespace {

// IBM System-34 MFM gap and sync sizes (bytes).
constexpr int kGap4a = 80, kSync = 12, kGap1 = 50, kGap2 = 22, kGap4b = 40;
constexpr std::uint8_t kGapByte = 0x4E, kSyncByte = 0x00;
constexpr std::uint8_t kIam = 0xFC, kIdam = 0xFE, kDam = 0xFB, kDeletedDam = 0xF8;

void write_crc(MfmTrackWriter& w, std::uint16_t crc, bool corrupt) {
  if (corrupt) {
    crc ^= 0xFFFF;
  }
  w.write_byte(static_cast<std::uint8_t>(crc >> 8));
  w.write_byte(static_cast<std::uint8_t>(crc & 0xFF));
}

std::uint16_t a1a1a1(std::uint16_t crc) {
  for (int i = 0; i < 3; ++i) {
    crc = crc16::update(crc, 0xA1);
  }
  return crc;
}

std::uint16_t data_field_crc(std::uint8_t mark, const std::vector<std::uint8_t>& data) {
  auto crc = crc16::update(a1a1a1(crc16::kInit), mark);
  for (const auto b : data) {
    crc = crc16::update(crc, b);
  }
  return crc;
}

// A byte is weak where the recorded copies disagree.
std::vector<bool> weak_bytes(const std::vector<std::vector<std::uint8_t>>& copies, int size) {
  std::vector<bool> mask;
  if (copies.size() < 2) {
    return mask;
  }
  mask.resize(static_cast<std::size_t>(size));
  for (std::size_t i = 0; i < mask.size(); ++i) {
    const std::uint8_t first = i < copies[0].size() ? copies[0][i] : 0;
    for (std::size_t c = 1; c < copies.size(); ++c) {
      const std::uint8_t v = i < copies[c].size() ? copies[c][i] : 0;
      if (v != first) {
        mask[i] = true;
        break;
      }
    }
  }
  return mask;
}

} // namespace

std::uint16_t id_field_crc(std::uint8_t c, std::uint8_t h, std::uint8_t r, std::uint8_t n) {
  auto crc = crc16::update(a1a1a1(crc16::kInit), kIdam);
  for (const auto b : {c, h, r, n}) {
    crc = crc16::update(crc, b);
  }
  return crc;
}

std::shared_ptr<const MfmTrack> build_standard_track(const std::vector<TrackSector>& sectors, int gap3,
                                                     int index_gap) {
  MfmTrackWriter w;
  if (index_gap > 0) {
    w.write_bytes(kGapByte, index_gap);
  } else {
    w.write_bytes(kGapByte, kGap4a);
    w.write_bytes(kSyncByte, kSync);
    w.write_sync_c2();
    w.write_sync_c2();
    w.write_sync_c2();
    w.write_byte(kIam);
    w.write_bytes(kGapByte, kGap1);
  }
  for (const auto& s : sectors) {
    // ID field: sync, A1 A1 A1 FE C H R N, CRC
    w.write_bytes(kSyncByte, kSync);
    w.write_sync_a1();
    w.write_sync_a1();
    w.write_sync_a1();
    w.write_byte(kIdam);
    for (const auto b : {s.c, s.h, s.r, s.n}) {
      w.write_byte(b);
    }
    write_crc(w, id_field_crc(s.c, s.h, s.r, s.n), s.id_crc_error);
    w.write_bytes(kGapByte, kGap2);
    if (s.no_data) {
      // the data field's room left as gap, so the track keeps its length
      const int size = s.data_size_override > 0 ? s.data_size_override : s.size_bytes();
      w.write_bytes(kGapByte, kSync + 4 + size + 2 + gap3);
      continue;
    }
    // Data field: sync, A1 A1 A1 DAM, data, CRC
    w.write_bytes(kSyncByte, kSync);
    w.write_sync_a1();
    w.write_sync_a1();
    w.write_sync_a1();
    const std::uint8_t dam = s.deleted ? kDeletedDam : kDam;
    auto crc = crc16::update(a1a1a1(crc16::kInit), dam);
    w.write_byte(dam);
    const int size = s.data_size_override > 0 ? s.data_size_override : s.size_bytes();
    const auto weak = weak_bytes(s.weak_copies, size);
    const auto& src = !s.weak_copies.empty() ? s.weak_copies[0] : s.data;
    for (int i = 0; i < size; ++i) {
      const auto idx = static_cast<std::size_t>(i);
      const std::uint8_t d = idx < src.size() ? src[idx] : 0;
      crc = crc16::update(crc, d);
      if (!weak.empty() && weak[idx]) {
        w.write_byte_weak(d);
      } else {
        w.write_byte(d);
      }
    }
    write_crc(w, crc, s.data_crc_error);
    w.write_bytes(kGapByte, gap3);
  }
  w.write_bytes(kGapByte, kGap4b);
  return w.build();
}

std::vector<SectorLocation> decode_sector_locations(const MfmTrack& track, WeakBitRng& rng, bool nested) {
  MfmTrackReader r(track, rng);
  std::vector<SectorLocation> list;
  std::unordered_set<int> seen;
  int pos = 0;
  std::optional<DecodedSector> pending;
  for (;;) {
    std::uint8_t mark = 0;
    int a1 = 0, sync_start = 0;
    if (!r.find_address_mark(pos, mark, a1, sync_start)) {
      break;
    }
    // One revolution is done once a mark comes round again.
    if (!seen.insert(sync_start).second) {
      break;
    }
    if (mark == kIdam) {
      const auto chrn = r.read_bytes(pos, 4);
      const auto crc = r.read_bytes(pos, 2);
      const auto read = static_cast<std::uint16_t>((crc[0] << 8) | crc[1]);
      DecodedSector s;
      s.c = chrn[0];
      s.h = chrn[1];
      s.r = chrn[2];
      s.n = chrn[3];
      s.id_crc_ok = read == id_field_crc(s.c, s.h, s.r, s.n);
      pending = std::move(s);
    } else if (mark == kDam || mark == kDeletedDam) {
      const int n = pending ? pending->n : 2;
      const int size = 128 << (n & 7);
      const int data_start = pos;
      // The search for the next mark goes on from here, not from the end: a protection can put a sector's ID inside
      // the data of another, and a controller looking for an ID doesn't know that it is passing data.
      int end = pos;
      auto data = r.read_bytes(end, size);
      const auto crc = r.read_bytes(end, 2);
      const auto read = static_cast<std::uint16_t>((crc[0] << 8) | crc[1]);
      if (pending) {
        pending->data_crc_ok = read == data_field_crc(mark, data);
        pending->data = std::move(data);
        pending->has_data = true;
        pending->deleted = mark == kDeletedDam;
        list.push_back({std::move(*pending), data_start});
        pending.reset();
      }
      if (nested) {
        pos = data_start;
      }
    }
  }
  return list;
}

std::vector<LoneId> lone_ids(const MfmTrack& track, WeakBitRng& rng) {
  MfmTrackReader r(track, rng);
  std::vector<LoneId> out;
  std::unordered_set<int> seen;
  std::optional<DecodedSector> pending;
  std::size_t with_data = 0;
  int pos = 0, data_end = 0;
  for (;;) {
    std::uint8_t mark = 0;
    int a1 = 0, sync_start = 0;
    if (!r.find_address_mark(pos, mark, a1, sync_start)) {
      break;
    }
    const bool again = !seen.insert(sync_start).second;
    if (mark == kIdam) {
      if (pending) { // another ID before any data
        out.push_back({std::move(*pending), with_data});
        pending.reset();
      }
      if (again) {
        break;
      }
      if (pos < data_end) {
        continue; // inside another sector's data
      }
      const auto chrn = r.read_bytes(pos, 4);
      const auto crc = r.read_bytes(pos, 2);
      DecodedSector s;
      s.c = chrn[0];
      s.h = chrn[1];
      s.r = chrn[2];
      s.n = chrn[3];
      s.id_crc_ok = static_cast<std::uint16_t>((crc[0] << 8) | crc[1]) == id_field_crc(s.c, s.h, s.r, s.n);
      pending = std::move(s);
    } else if (again) {
      break;
    } else if ((mark == kDam || mark == kDeletedDam) && pending) {
      data_end = pos + ((128 << (pending->n & 7)) + 2) * 16;
      ++with_data;
      pending.reset();
    }
  }
  return out;
}

std::vector<DecodedSector> decode_sectors(const MfmTrack& track, WeakBitRng& rng) {
  std::vector<DecodedSector> out;
  for (auto& loc : decode_sector_locations(track, rng)) {
    out.push_back(std::move(loc.sector));
  }
  return out;
}

std::vector<TrackSector> to_track_sectors(const MfmTrack& track, WeakBitRng& rng) {
  std::vector<TrackSector> out;
  auto sectors = decode_sectors(track, rng);
  // Weak cells read differently each time: read them again, for the copies that show where.
  std::vector<std::vector<DecodedSector>> again;
  if (std::ranges::any_of(track.weak_mask(), [](std::uint8_t b) { return b != 0; })) {
    again = {decode_sectors(track, rng), decode_sectors(track, rng)};
  }
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    auto& d = sectors[i];
    TrackSector s;
    const auto same_place = [&](const auto& read) {
      return i < read.size() && read[i].r == d.r && read[i].n == d.n && read[i].data.size() == d.data.size();
    };
    if (!again.empty() && std::ranges::all_of(again, same_place) &&
        std::ranges::any_of(again, [&](const auto& read) { return read[i].data != d.data; })) {
      s.weak_copies = {d.data, again[0][i].data, again[1][i].data};
    }
    s.c = d.c;
    s.h = d.h;
    s.r = d.r;
    s.n = d.n;
    s.data = std::move(d.data);
    s.deleted = d.deleted;
    s.id_crc_error = !d.id_crc_ok;
    s.data_crc_error = !d.data_crc_ok;
    out.push_back(std::move(s));
  }
  return out;
}

TrackBytes track_bytes(const MfmTrack& track, WeakBitRng& rng, bool wd2797) {
  TrackBytes out;
  const int count = track.cell_count();
  MfmTrackReader reader(track, rng);
  const auto is_sync = [](std::uint16_t cells) {
    return cells == MfmTrackWriter::kSyncA1 || cells == MfmTrackWriter::kSyncC2;
  };
  bool mark = false; // the last byte was a sync
  for (int pos = 0; pos + 16 <= count;) {
    // a sync that starts within this byte's cells moves the boundary to it
    for (int k = 1; k < 16 && pos + k + 16 <= count; ++k) {
      const auto cells = track.window16(pos + k);
      const bool across_mark = wd2797 && mark && cells == MfmTrackWriter::kSyncC2;
      if (is_sync(cells) && !across_mark) {
        pos += k;
        break;
      }
    }
    mark = is_sync(track.window16(pos));
    out.bytes.push_back(reader.read_byte_at(pos));
    pos += 16;
    out.ends.push_back(pos);
  }
  return out;
}

} // namespace vitrine::devices::mfm_format

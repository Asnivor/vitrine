// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Dirk Best, Wilbert Pol, tim lindner
// Derived from: MAME @ db241df3f0 src/lib/formats/trs80_dsk.cpp (JV1 and JV3) and dmk_dsk.cpp (DMK): the sector
//               orders, sizes and flags, JV1's deleted directory track, and DMK's IDAM table and
//               doubled single-density bytes
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The disk images, from MAME's trs80_dsk.cpp (JV1 and JV3) and dmk_dsk.cpp (DMK), both BSD-3-Clause:
// the sector orders and sizes, JV1's deleted directory track, JV3's descriptor flags, and DMK's IDAM
// table and doubled single-density bytes. The images become flux through the shared FM and MFM track
// builders, so the WD1771/FD1793 in the core finds ordinary address marks and CRCs.

#include "devices/storage/floppy/formats/trs80/trs80_formats.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string>

namespace vitrine::devices {

namespace {

constexpr int kJv1Sectors = 10, kJv1SectorSize = 256;
constexpr int kJv3Header = 2901 * 3 + 1;

std::uint16_t le16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

std::shared_ptr<const MfmTrack> build_track(int cylinder, int side, std::vector<TrackSector> sectors, bool mfm,
                                            bool directory_track = false, std::uint8_t directory_mark = 0) {
  if (mfm) {
    return mfm_format::build_standard_track(sectors, 22);
  }
  if (directory_track) {
    for (auto& s : sectors) {
      s.fm_mark = directory_mark;
    }
  }
  return fm_format::build_standard_track(sectors, 21);
}

TrackSector sector(int c, int h, int r, int size, const std::uint8_t* data, bool deleted = false) {
  TrackSector s;
  s.c = static_cast<std::uint8_t>(c);
  s.h = static_cast<std::uint8_t>(h);
  s.r = static_cast<std::uint8_t>(r);
  s.n = static_cast<std::uint8_t>(size == 128 ? 0 : size == 256 ? 1 : size == 512 ? 2 : 3);
  s.data.assign(data, data + size);
  s.deleted = deleted;
  return s;
}

// JV1: a plain string of 256-byte sectors, ten a track, each track in turn, single density and one side.
bool is_jv1(std::size_t size) {
  return size == 35u * kJv1Sectors * kJv1SectorSize || size == 40u * kJv1Sectors * kJv1SectorSize ||
         size == 80u * kJv1Sectors * kJv1SectorSize;
}

// Track 17 is taken for the directory.
FluxDisk load_jv1(std::span<const std::uint8_t> data, std::uint8_t directory_mark) {
  const int tracks = static_cast<int>(data.size() / (kJv1Sectors * kJv1SectorSize));
  FluxDisk disk;
  disk.declare_geometry(tracks, 1);
  for (int t = 0; t < tracks; ++t) {
    std::vector<TrackSector> sectors;
    for (int r = 0; r < kJv1Sectors; ++r) {
      const auto* p =
          data.data() + (static_cast<std::size_t>(t) * kJv1Sectors + static_cast<std::size_t>(r)) * kJv1SectorSize;
      sectors.push_back(sector(t, 0, r, kJv1SectorSize, p));
    }
    disk.set_track(t, 0, build_track(t, 0, std::move(sectors), false, t == 17, directory_mark));
  }
  return disk;
}

// JV3: a table of 2901 sector descriptors (track, sector, flags) then the sectors' data in the same
// order, which is their order on the disk. A track is single density unless one of its sectors says MFM. (MAME sorts
// the sectors, and adds the numbers that a track doesn't have.)
} // namespace

bool is_jv3(std::span<const std::uint8_t> data) {
  if (data.size() < static_cast<std::size_t>(kJv3Header)) {
    return false;
  }
  if (data[0x21FF] != 0 && data[0x21FF] != 0xFF) {
    return false;
  }
  if (data[1] >= 19) {
    return false;
  }
  // a disk of another machine that begins with zeros isn't one: the table names a sector once
  const auto entry = [&](std::size_t i) { return data[3 * i] << 8 | data[3 * i + 1]; };
  if (entry(0) == entry(1) || entry(1) == entry(2) || entry(0) == entry(2)) {
    return false;
  }
  // DMK's own header has zeros here; JV3 has descriptors.
  std::uint8_t probe = 0;
  for (int i = 5; i < 16; ++i) {
    probe = static_cast<std::uint8_t>(probe | data[static_cast<std::size_t>(i)]);
  }
  return probe != 0;
}

bool is_dmk(std::span<const std::uint8_t> data) {
  if (data.size() < 16 || (data[0] != 0 && data[0] != 0xFF)) {
    return false;
  }
  for (std::size_t i = 5; i < 16; ++i) {
    if (data[i] != 0) {
      return false;
    }
  }
  const std::size_t tracks = data[1], heads = (data[4] & 0x10) != 0 ? 1 : 2, track_size = le16(&data[2]);
  return tracks != 0 && track_size > 0x80 && track_size <= 0x3FFF && data.size() >= 16 + tracks * heads * track_size;
}

namespace {

FluxDisk load_jv3(std::span<const std::uint8_t> data, std::uint8_t directory_mark) {
  struct Entry {
    int track, sector, side, size;
    bool unused, deleted, mfm, crc_error;
    std::uint8_t fm_mark;
    std::size_t data_offset;
  };
  std::vector<Entry> entries;
  std::size_t data_offset = static_cast<std::size_t>(kJv3Header);
  for (int i = 0; i < 2901; ++i) {
    Entry e{};
    e.track = data[static_cast<std::size_t>(i * 3)];
    e.sector = data[static_cast<std::size_t>(i * 3 + 1)];
    const std::uint8_t flags = data[static_cast<std::size_t>(i * 3 + 2)];
    e.unused = e.track == 0xFF;
    e.side = (flags & 0x10) != 0 ? 1 : 0;
    // double density: 20 is a deleted mark; single: 20, 40 and 60 are FA, F9 and F8
    e.deleted = (flags & 0x80) != 0 && (flags & 0x60) == 0x20;
    const auto mark = static_cast<std::uint8_t>(0xFB - ((flags & 0x60) >> 5));
    e.fm_mark = (flags & 0x80) != 0 || mark == 0xFB ? 0 : mark == 0xFA ? directory_mark : mark;
    e.mfm = (flags & 0x80) != 0;
    e.crc_error = (flags & 8) != 0;
    const int code = flags & 3;
    e.size = 128 << ((e.unused ? code ^ 2 : code ^ 1));
    e.data_offset = data_offset;
    data_offset += static_cast<std::size_t>(e.size);
    entries.push_back(e);
  }
  int tracks = 0, sides = 1;
  for (const auto& e : entries) {
    if (!e.unused) {
      tracks = std::max(tracks, e.track + 1);
      sides = std::max(sides, e.side + 1);
    }
  }
  FluxDisk disk;
  disk.declare_geometry(tracks, sides);
  for (int side = 0; side < sides; ++side) {
    for (int track = 0; track < tracks; ++track) {
      std::vector<TrackSector> sectors;
      bool mfm = false;
      for (const auto& e : entries) {
        if (e.unused || e.track != track || e.side != side) {
          continue;
        }
        mfm = mfm || e.mfm;
        const bool whole = e.data_offset + static_cast<std::size_t>(e.size) <= data.size();
        const std::vector<std::uint8_t> filler(static_cast<std::size_t>(e.size), 0xE5);
        sectors.push_back(
            sector(track, side, e.sector, e.size, whole ? data.data() + e.data_offset : filler.data(), e.deleted));
        sectors.back().fm_mark = e.fm_mark;
        sectors.back().no_data = !whole;
        sectors.back().data_crc_error = e.crc_error;
      }
      if (!sectors.empty()) {
        disk.set_track(track, side, build_track(track, side, std::move(sectors), mfm));
      }
    }
  }
  return disk;
}

// DMK: a header (tracks, track length, flags), then each track's 0x80-byte table of where its ID marks are and its
// bytes. Single density stores each byte twice; a pointer's top bit says that the field is MFM. The track goes on the
// disk as it is, gaps, sums and all, each part in its own density.

// The bytes before a mark: 00s in single density and A1s in double. A dump whose reader found its place in the bits
// only there has the first of them, or in single density the last, wrong (dumps of 8-inch disks have 28 A1 A1 FE).
bool before_mark(const std::uint8_t* raw, int mark, bool mfm, int stride) {
  if (mark < 0x80 + 3 * stride) {
    return false;
  }
  if (mfm) {
    return raw[mark - 1] == 0xA1 && raw[mark - 2] == 0xA1;
  }
  return raw[mark - 2 * stride] == 0 && raw[mark - 3 * stride] == 0;
}

// Where the data mark of the ID at `id` is, before `limit`; 0 if it has none.
int data_mark(const std::uint8_t* raw, int id, int limit, bool mfm, int stride) {
  for (int i = id + 7 * stride; i + stride < limit; i += stride) {
    if (raw[i] < 0xF8 || raw[i] > 0xFB) {
      continue;
    }
    if (before_mark(raw, i, mfm, stride)) {
      return i;
    }
  }
  return 0;
}

// A byte in single density: each of its bits is a clock and a data pulse, four cells of 2 us.
void write_fm(MfmTrackWriter& w, std::uint8_t value, std::uint8_t clock = 0xFF) {
  std::array<std::uint8_t, 4> cells{};
  for (int bit = 0; bit < 8; ++bit) {
    const int pulses = ((clock >> (7 - bit)) & 1) << 3 | ((value >> (7 - bit)) & 1) << 1;
    cells[static_cast<std::size_t>(bit / 2)] |= static_cast<std::uint8_t>(pulses << (bit % 2 == 0 ? 4 : 0));
  }
  w.write_raw_cells(cells, 32);
}

std::shared_ptr<const MfmTrack> dmk_track(const std::uint8_t* raw, int size, int fm_stride) {
  struct Field {
    int id, mark, end; // the end of the data's sum
    bool mfm;
  };
  constexpr int kRevolution = 100'000; // cells of 2 us at 300 rpm
  std::vector<Field> fields;
  for (int i = 0; i < 64; ++i) {
    const int entry = le16(raw + i * 2), id = entry & 0x3FFF;
    if (entry == 0) {
      break;
    }
    const bool mfm = (entry & 0x8000) != 0;
    if (id >= 0x80 + 15 && id + 7 * (mfm ? 1 : fm_stride) < size && raw[id] == 0xFE &&
        (fields.empty() || id > fields.back().id)) {
      fields.push_back({id, 0, 0, mfm});
    }
  }
  if (fields.empty()) {
    return nullptr;
  }
  for (std::size_t k = 0; k < fields.size(); ++k) {
    auto& f = fields[k];
    const int stride = f.mfm ? 1 : fm_stride;
    f.mark = data_mark(raw, f.id, k + 1 < fields.size() ? fields[k + 1].id : size, f.mfm, stride);
    f.end = f.mark == 0 ? f.id + 7 * stride : f.mark + ((128 << (raw[f.id + 4 * stride] & 3)) + 3) * stride;
  }
  MfmTrackWriter w;
  std::size_t k = 0;
  const auto three = [&](int at, std::uint8_t value) { // the bytes before a mark
    return at >= 0x83 && raw[at - 1] == value && raw[at - 2] == value && raw[at - 3] == value;
  };
  // The pairs that single density's bytes are stored in may begin at an odd offset: they follow the field's mark.
  const auto in_step = [&](int at) { return fields[k].mfm ? at : at + (fields[k].id - at) % fm_stride; };
  for (int at = in_step(0x80); at < size;) {
    // a field's sync, and the A1s before its mark, are in its own density
    while (k + 1 < fields.size() && at >= fields[k + 1].id - (fields[k + 1].mfm ? 15 : 6 * fm_stride)) {
      ++k;
      at = in_step(at);
    }
    const auto& f = fields[k];
    if (at > fields.back().end && w.cell_count() >= kRevolution) {
      break; // the dump runs on a little past the turn
    }
    auto value = raw[at];
    bool sync = false; // part of what stands before a mark
    const int stride = f.mfm ? 1 : fm_stride;
    for (int n = 1; n <= (f.mfm ? 3 : 1); ++n) {
      const int mark = at + n * stride;
      sync = sync || ((mark == f.id || (f.mark != 0 && mark == f.mark)) && before_mark(raw, mark, f.mfm, fm_stride));
    }
    if (sync) {
      value = f.mfm ? 0xA1 : 0x00;
    }
    if (f.mfm) {
      bool before_index = false;
      for (int n = 1; n <= 3 && at + n < size; ++n) {
        before_index =
            before_index || (value == 0xC2 && raw[at + n] == 0xFC && at < f.id && three(at + n, value));
      }
      if (sync) {
        w.write_sync_a1();
      } else if (before_index) {
        w.write_sync_c2();
      } else {
        w.write_byte(value);
      }
      ++at;
    } else {
      const bool index = value == 0xFC && at < fields.front().id && at >= 0x80 + fm_stride && raw[at - fm_stride] == 0;
      write_fm(w, value, at == f.id || (f.mark != 0 && at == f.mark) ? 0xC7 : index ? 0xD7 : 0xFF);
      at += fm_stride;
    }
  }
  return w.build();
}

// A dump may run on past the tracks its header gives (TOSEC's BASICG 1.01.01 has one track more than its 80).
bool parse_dmk(std::span<const std::uint8_t> data, FluxDisk& disk) {
  if (!is_dmk(data)) {
    return false;
  }
  const int tracks = data[1];
  const int heads = (data[4] & 0x10) != 0 ? 1 : 2;
  const int track_size = le16(&data[2]);
  const int fm_stride = (data[4] & 0xC0) != 0 ? 1 : 2;
  disk.declare_geometry(tracks, heads);
  for (int track = 0; track < tracks; ++track) {
    for (int side = 0; side < heads; ++side) {
      const auto* raw =
          data.data() + 16 + (static_cast<std::size_t>(heads) * track + side) * static_cast<std::size_t>(track_size);
      if (auto made = dmk_track(raw, track_size, fm_stride)) {
        disk.set_track(track, side, std::move(made));
      }
    }
  }
  return true;
}

} // namespace

FluxDisk load_trs80_disk(std::span<const std::uint8_t> data, std::string_view name, bool fd1771) {
  const std::uint8_t directory_mark = fd1771 ? 0xFA : 0xF8;
  FluxDisk disk;
  if (parse_dmk(data, disk)) {
    return disk;
  }
  if (is_jv3(data)) {
    return load_jv3(data, directory_mark);
  }
  if (is_jv1(data.size())) {
    return load_jv1(data, directory_mark);
  }
  if (is_known_disk_image(data)) {
    return load_disk_image(data);
  }
  throw DiskFormatError("Not a TRS-80 disk image (" + std::to_string(data.size()) + " bytes): " + std::string(name) +
                        " is not JV1, JV3 or DMK");
}

WrittenDisk trs80_disk_from_flux(const FluxDisk& disk, std::string_view name) {
  // A single-density disk is written back as JV1, which every TRS-80 emulator reads. Anything else
  // goes back as an extended DSK when the shared writer can.
  bool jv1 = disk.sides() == 1 && disk.cylinders() > 0;
  std::vector<std::vector<DecodedSector>> tracks;
  WeakBitRng rng(0);
  for (int t = 0; jv1 && t < disk.cylinders(); ++t) {
    const auto track = disk.track(t, 0);
    if (!track) {
      jv1 = false;
      break;
    }
    tracks.push_back(fm_format::decode_sectors(*track, rng));
    if (tracks.back().size() != kJv1Sectors) {
      jv1 = false;
      break;
    }
  }
  if (jv1) {
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(disk.cylinders()) * kJv1Sectors * kJv1SectorSize);
    for (const auto& track : tracks) {
      for (int r = 0; r < kJv1Sectors; ++r) {
        const auto& sector = track[static_cast<std::size_t>(r)];
        for (int i = 0; i < kJv1SectorSize; ++i) {
          out.push_back(i < static_cast<int>(sector.data.size()) ? sector.data[static_cast<std::size_t>(i)] : 0xE5);
        }
      }
    }
    return {std::move(out), "jv1"};
  }
  if (auto written = write_disk_image(disk, name, "dsk")) {
    return *std::move(written);
  }
  return {};
}

} // namespace vitrine::devices

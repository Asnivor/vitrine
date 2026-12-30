// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/look/disk_map.h"

#include "devices/storage/floppy/analysis/gcr_disk_info.h"
#include "devices/storage/floppy/formats/apple/apple_disk.h"
#include "devices/storage/floppy/media/amiga_format.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "media/medium/recorded.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

namespace vitrine::media {
namespace {

constexpr std::uint64_t kLargestFloppy = 4u << 20;

bool is_one_of(std::string_view id, std::initializer_list<std::string_view> ids) {
  return std::ranges::find(ids, id) != ids.end();
}

// ---- MFM and FM ----

constexpr int kMfmCells = 16, kFmCells = 32; // a byte; FM is held in MFM's cells, two for each of its own
constexpr int kIdField = 3 + 1 + 4 + 2;      // the syncs, the mark, C H R N and the check
constexpr int kCheck = 2;

// Where each ID field on an MFM track starts.
struct IdField {
  int start = 0; // cell
  std::array<int, 4> chrn{};
  bool ok = false, used = false; // its check; by a sector with data
};
std::vector<IdField> id_fields(const devices::MfmTrack& track) {
  devices::WeakBitRng rng(1);
  devices::MfmTrackReader reader(track, rng);
  std::vector<IdField> out;
  std::vector<int> marks; // of every kind: a game's own format may have none that is an ID's
  int at = 0;
  for (int most = 0; most < 4096; ++most) {
    std::uint8_t mark = 0;
    int syncs = 0, start = 0;
    if (!reader.find_address_mark(at, mark, syncs, start)) {
      break;
    }
    start %= std::max(1, track.cell_count());
    if (std::ranges::find(marks, start) != marks.end()) {
      break; // round again
    }
    marks.push_back(start);
    if (mark == 0xFE) {
      const auto id = reader.read_bytes(at, 4);
      const auto check = reader.read_bytes(at, 2);
      IdField field;
      field.start = start;
      std::ranges::copy(id, field.chrn.begin());
      field.ok = (check[0] << 8 | check[1]) == devices::mfm_format::id_field_crc(id[0], id[1], id[2], id[3]);
      out.push_back(field);
    }
  }
  std::ranges::sort(out, {}, &IdField::start);
  return out;
}

// How thick the bits are round a track. MFM's patterns have a one in every two to four cells, GCR's more.
constexpr int kSurfaceSteps = 2048;
template <class Bit> std::vector<std::uint8_t> surface_of(int cells, const Bit& bit) {
  std::vector<std::uint8_t> out;
  if (cells < kSurfaceSteps) {
    return out;
  }
  for (int n = 0; n < kSurfaceSteps; ++n) {
    const auto at = [&](int step) { return static_cast<int>(static_cast<std::int64_t>(step) * cells / kSurfaceSteps); };
    const int from = at(n), to = at(n + 1);
    int ones = 0;
    for (int i = from; i < to; ++i) {
      ones += bit(i) ? 1 : 0;
    }
    const double share = static_cast<double>(ones) / (to - from);
    out.push_back(static_cast<std::uint8_t>(std::clamp((share - 0.2) / 0.45, 0.0, 1.0) * 255));
  }
  return out;
}

int ahead(int from, int to, int round) { return ((to - from) % round + round) % round; }

MapTrack amiga_track(const devices::MfmTrack& track, const std::vector<devices::SectorLocation>& found) {
  namespace amiga = devices::amiga_format;
  const int cells = track.cell_count();
  MapTrack out;
  out.encoding = "MFM, the Amiga's";
  out.bytes = cells / kMfmCells;
  for (const auto& [s, data] : found) {
    MapSector m;
    m.track = s.c;
    m.head = s.h;
    m.number = s.r;
    m.bytes = amiga::kSectorBytes;
    m.id_ok = s.id_crc_ok;
    m.data_ok = s.data_crc_ok;
    const int start = ahead(amiga::kHeaderCells, data, cells);
    for (int i = 0; i < amiga::kSectorCells && !m.weak; ++i) {
      m.weak = track.weak((start + i) % cells);
    }
    m.start = static_cast<double>(start) / cells;
    m.length = static_cast<double>(amiga::kSectorCells) / cells;
    out.sectors.push_back(m);
  }
  std::ranges::stable_sort(out.sectors, {}, &MapSector::start);
  return out;
}

MapTrack flux_track(const devices::MfmTrack& track) {
  MapTrack out;
  const int cells = track.cell_count();
  if (cells <= 0) {
    return out;
  }
  // twice with other draws of the weak cells: a sector that comes back different is weak
  devices::WeakBitRng one(1), two(2);
  auto found = devices::mfm_format::decode_sector_locations(track, one);
  auto again = devices::mfm_format::decode_sector_locations(track, two);
  int width = kMfmCells;
  devices::WeakBitRng three(1), four(2);
  if (auto single = devices::fm_format::decode_sector_locations(track, three); single.size() > found.size()) {
    found = std::move(single);
    again = devices::fm_format::decode_sector_locations(track, four);
    width = kFmCells;
  }
  if (const auto amiga = devices::amiga_format::decode_sector_locations(track); amiga.size() > found.size()) {
    return amiga_track(track, amiga);
  }
  out.encoding = found.empty() ? "" : width == kMfmCells ? "MFM" : "FM";
  out.bytes = cells / width;
  auto fields = width == kMfmCells ? id_fields(track) : std::vector<IdField>{};
  for (std::size_t i = 0; i < found.size(); ++i) {
    const auto& s = found[i].sector;
    MapSector m;
    m.track = s.c;
    m.head = s.h;
    m.number = s.r;
    m.size_code = s.n;
    m.bytes = static_cast<int>(s.data.size());
    m.deleted = s.deleted;
    m.id_ok = s.id_crc_ok;
    m.data_ok = s.data_crc_ok || !s.has_data;
    m.has_data = s.has_data;
    m.weak = i < again.size() && again[i].sector.data != s.data;
    int start = 0, end = 0;
    if (s.has_data) {
      const int data = found[i].data_start_cell;
      end = data + (m.bytes + kCheck) * width;
      start = data - 44 * width; // as a standard track has it, unless the ID field itself is found
      int nearest = cells;
      IdField* own = nullptr;
      for (auto& f : fields) {
        if (const int before = ahead(f.start, data, cells); before < nearest && before < 128 * width) {
          nearest = before;
          start = data - before;
          own = &f;
        }
      }
      if (own != nullptr) {
        own->used = true;
      }
      for (auto& f : fields) { // a protection can put an ID inside another sector's data
        f.used |= ahead(data, f.start, cells) < m.bytes * width;
      }
    }
    for (const auto& f : fields) {
      const int gap = ahead(end, f.start, cells) / width;
      m.gap = m.gap < 0 ? gap : std::min(m.gap, gap);
    }
    m.start = static_cast<double>(ahead(0, start, cells)) / cells;
    m.length = std::min(1.0, static_cast<double>(end - start) / cells);
    out.sectors.push_back(m);
  }
  for (const auto& f : fields) { // those that no data follows
    if (f.used) {
      continue;
    }
    MapSector m;
    m.track = f.chrn[0];
    m.head = f.chrn[1];
    m.number = f.chrn[2];
    m.size_code = f.chrn[3];
    m.id_ok = f.ok;
    m.has_data = false;
    m.data_ok = true;
    m.start = static_cast<double>(f.start) / cells;
    m.length = static_cast<double>(kIdField * width) / cells;
    out.sectors.push_back(m);
  }
  std::ranges::stable_sort(out.sectors, {}, &MapSector::start);
  return out;
}

DiskMap flux_map(const devices::FluxDisk& disk, const std::optional<FluxLayout>& layout) {
  DiskMap out;
  out.recorded = true;
  out.cylinders = disk.cylinders();
  out.sides = std::max(1, disk.sides());
  for (int c = 0; c < disk.cylinders(); ++c) {
    for (int side = 0; side < out.sides; ++side) {
      const auto track = disk.track(c, side);
      auto t = track != nullptr ? flux_track(*track) : MapTrack{};
      if (track != nullptr) {
        t.surface = surface_of(track->cell_count(), [&](int i) { return track->cell(i); });
      }
      t.cylinder = c;
      t.side = side;
      t.number = c;
      std::vector<int> placed; // a second copy of a sector isn't the one among the disk's sectors
      for (auto& s : t.sectors) {
        if (!layout || !s.has_data || !s.id_ok || c >= layout->cylinders || side >= layout->sides) {
          continue;
        }
        const int n = s.number - layout->first_sector;
        if (n >= 0 && n < layout->sectors && s.bytes == layout->sector_size &&
            std::ranges::find(placed, n) == placed.end()) {
          s.at = static_cast<std::uint64_t>((c * layout->sides + side) * layout->sectors + n) *
                 static_cast<std::uint64_t>(layout->sector_size);
          placed.push_back(n);
        }
      }
      out.tracks.push_back(std::move(t));
    }
  }
  return out;
}

// ---- Commodore's GCR ----

DiskMap gcr_map(const devices::GcrDisk& disk, bool recorded, bool two_sides, std::uint64_t size) {
  constexpr std::uint64_t kSide = 683 * 256; // the first side of a 1571's disk, 35 tracks
  DiskMap out;
  out.recorded = recorded;
  out.sides = two_sides ? 2 : 1;
  for (int half = 0; half < devices::GcrDisk::kHalfTracks; ++half) {
    for (int side = 0; side < out.sides; ++side) {
      const auto& track = (side == 0 ? disk.tracks : disk.second_side)[static_cast<std::size_t>(half)];
      const auto blocks = devices::gcr_track_blocks(track);
      const int number = half / 2 + 1;
      if (blocks.empty() && ((half & 1) != 0 || number > 35)) {
        continue; // nothing between the tracks, or past the last, is as it should be
      }
      MapTrack t;
      t.cylinder = half / 2;
      t.side = side;
      t.number = 1 + half / 2.0;
      t.encoding = blocks.empty() ? "" : "GCR";
      t.bytes = static_cast<int>(track.bit_count / 8);
      t.unusual = (half & 1) != 0 || number > 35;
      if (recorded) {
        t.surface = surface_of(static_cast<int>(track.bit_count),
                               [&](int i) { return track.bit(static_cast<std::uint32_t>(i)); });
      }
      std::uint64_t first = side == 0 ? 0 : kSide;
      for (int n = 1; n < number; ++n) {
        first += static_cast<std::uint64_t>(devices::gcr_sectors(n)) * 256;
      }
      const auto bits = std::max(1u, track.bit_count);
      for (std::size_t i = 0; i < blocks.size(); ++i) {
        const auto& b = blocks[i];
        MapSector s;
        s.track = b.header_track;
        s.head = side;
        s.number = b.sector;
        s.bytes = b.has_data ? 256 : 0;
        s.id_ok = b.header_ok;
        s.has_data = b.has_data;
        s.data_ok = b.data_ok;
        s.start = static_cast<double>(b.start) / bits;
        s.length = static_cast<double>((b.end + bits - b.start) % bits) / bits;
        s.gap = static_cast<int>((blocks[(i + 1) % blocks.size()].start + bits - b.end) % bits / 8);
        const auto at = first + static_cast<std::uint64_t>(b.sector) * 256;
        if ((half & 1) == 0 && b.has_data && b.sector < devices::gcr_sectors(number) && at + 256 <= size) {
          s.at = at;
        }
        t.sectors.push_back(s);
      }
      std::ranges::stable_sort(t.sectors, {}, &MapSector::start); // the reader begins at the first whole sync
      out.cylinders = std::max(out.cylinders, t.cylinder + 1);
      out.tracks.push_back(std::move(t));
    }
  }
  return out;
}

// ---- Apple's GCR ----

// The bytes a drive reads off a track, each with the cell it starts at, for once round and a sector more.
struct Nibble {
  std::uint8_t value;
  std::uint32_t at;
};
std::vector<Nibble> nibbles(const devices::apple_disk::Track& track) {
  std::vector<Nibble> out;
  std::uint8_t shift = 0;
  std::uint32_t start = 0;
  for (std::uint32_t i = 0; i < track.cells + std::min(track.cells, 8192u); ++i) {
    const bool bit = track.bit(i % track.cells);
    if (shift == 0) {
      start = i;
    }
    shift = static_cast<std::uint8_t>(shift << 1 | (bit ? 1 : 0)); // zeros before a byte's first one don't count
    if ((shift & 0x80) != 0) {
      out.push_back({shift, start});
      shift = 0;
    }
  }
  return out;
}

// A sector's 343 bytes of six bits each: every one is a code, and they add up to nothing.
bool data_sum_ok(std::span<const Nibble> codes) {
  static const auto kValues = [] {
    std::array<int, 256> all{};
    all.fill(-1);
    int value = 0;
    // the 64 bytes with their top bit set, two ones side by side besides it, and no more than one pair of zeros
    for (int b = 0x96; b < 256; ++b) {
      int pairs = 0;
      for (int k = 0; k < 7; ++k) {
        pairs += (b >> k & 3) == 0 ? 1 : 0;
      }
      if (pairs <= 1 && (b & b >> 1 & 0x3F) != 0 && b != 0xAA && b != 0xD5) {
        all[static_cast<std::size_t>(b)] = value++;
      }
    }
    return all;
  }();
  int sum = 0;
  for (const auto& code : codes) {
    const int value = kValues[code.value];
    if (value < 0) {
      return false;
    }
    sum ^= value;
  }
  return sum == 0;
}

DiskMap apple_map(const devices::apple_disk::Image& disk, std::uint64_t size) {
  constexpr std::array<int, 16> kDosOrder = {0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15};
  constexpr std::size_t kData = 343;
  DiskMap out;
  out.recorded = true;
  out.sides = 1;
  for (unsigned n = 0; n < 40; ++n) {
    const auto* track = disk.track(n * 4);
    if (track == nullptr && n >= 35) {
      continue;
    }
    MapTrack t;
    t.cylinder = static_cast<int>(n);
    t.number = n;
    if (track != nullptr && track->cells >= 1000) {
      t.bytes = static_cast<int>(track->cells / 8);
      const auto codes = nibbles(*track);
      const auto pair = [&](std::size_t i) { return ((codes[i].value << 1 | 1) & codes[i + 1].value) & 0xFF; };
      std::vector<std::uint32_t> ends;
      for (std::size_t i = 0; i + 14 < codes.size() && codes[i].at < track->cells; ++i) {
        if (codes[i].value != 0xD5 || codes[i + 1].value != 0xAA ||
            (codes[i + 2].value != 0x96 && codes[i + 2].value != 0xB5)) { // DOS 3.3's mark, or the 13-sector disks'
          continue;
        }
        MapSector s;
        s.track = pair(i + 5);
        s.number = pair(i + 7);
        s.id_ok = (pair(i + 3) ^ s.track ^ s.number ^ pair(i + 9)) == 0;
        s.has_data = false;
        auto end = codes[i + 13].at;
        const bool sixteen = codes[i + 2].value == 0x96;
        for (auto d = i + 11; d < i + 64 && d + 3 < codes.size(); ++d) {
          if (codes[d].value == 0xD5 && codes[d + 1].value == 0xAA && codes[d + 2].value == 0xAD) {
            const auto length = sixteen ? kData : std::size_t{411};
            s.has_data = d + 3 + length < codes.size();
            if (s.has_data) {
              s.bytes = 256;
              s.data_ok = !sixteen || data_sum_ok(std::span(codes).subspan(d + 3, length));
              end = codes[d + 3 + length].at;
            }
            break;
          }
        }
        s.start = static_cast<double>(codes[i].at) / track->cells;
        s.length = static_cast<double>(end - codes[i].at) / track->cells;
        const auto at = static_cast<std::uint64_t>(n) * 4096 +
                        static_cast<std::uint64_t>(kDosOrder[static_cast<std::size_t>(s.number & 15)]) * 256;
        if (sixteen && s.has_data && s.number < 16 && at + 256 <= size) {
          s.at = at;
        }
        t.encoding = "GCR";
        t.sectors.push_back(s);
        ends.push_back(end);
      }
      for (std::size_t i = 0; i < t.sectors.size(); ++i) {
        const auto next =
            static_cast<std::uint32_t>(std::lround(t.sectors[(i + 1) % t.sectors.size()].start * track->cells));
        t.sectors[i].gap = static_cast<int>((next + 2 * track->cells - ends[i]) % track->cells / 8);
      }
    }
    out.cylinders = static_cast<int>(n) + 1;
    out.tracks.push_back(std::move(t));
  }
  return out;
}

// ---- plain images: the sectors in their order, and nothing about where they were ----

struct Shape {
  int cylinders = 0, sides = 1, sectors = 0, size = 0;
  int first = 1; // the first sector's number
};

std::optional<Shape> shape_of(std::string_view id, std::uint64_t size, const Source& source,
                              const std::optional<FluxLayout>& layout) {
  if (layout && layout->sectors > 0 && layout->sector_size > 0) {
    return Shape{layout->cylinders, layout->sides, layout->sectors, layout->sector_size, layout->first_sector};
  }
  if (id == "d81") {
    return Shape{80, 2, 10, 512};
  }
  if (id == "adf" || id == "adz" || id == "dms") {
    return Shape{80, 2, size > 1'000'000 ? 22 : 11, 512, 0};
  }
  if (id == "mgt") {
    return Shape{80, 2, 10, 512};
  }
  if (id == "trd" || id == "scl") {
    return Shape{80, 2, 16, 256};
  }
  if (id == "ssd" || id == "dsd") {
    const int sides = id == "dsd" || size > 204'800 ? 2 : 1;
    return Shape{size > static_cast<std::uint64_t>(sides) * 102'400 ? 80 : 40, sides, 10, 256, 0};
  }
  if (id == "atr" || id == "xfd" || id == "atx" || id == "dcm") {
    const int bytes = size > 133'120 ? 256 : 128;
    return Shape{40, 1, size == 133'120 ? 26 : 18, bytes};
  }
  if (size == 143'360) { // an Apple II's
    return Shape{35, 1, 16, 256, 0};
  }
  // a FAT disk's boot sector says it
  const auto boot = source.bytes(0, 512);
  const int bytes = static_cast<int>(le16(boot, 11)), sectors = static_cast<int>(le16(boot, 24)),
            sides = static_cast<int>(le16(boot, 26));
  if ((bytes == 512 || bytes == 1024) && sectors >= 8 && sectors <= 36 && (sides == 1 || sides == 2)) {
    const auto track = static_cast<std::uint64_t>(bytes) * static_cast<std::uint64_t>(sectors * sides);
    if (size % track == 0 && size / track <= 86) {
      return Shape{static_cast<int>(size / track), sides, sectors, bytes};
    }
  }
  for (const int sector : {512, 256, 1024, 128}) {
    for (const int cylinders : {80, 40, 77, 35, 82}) {
      for (const int heads : {2, 1}) {
        for (const int count : {9, 10, 8, 18, 16, 15, 5, 11, 26}) {
          if (static_cast<std::uint64_t>(sector) * static_cast<std::uint64_t>(cylinders * heads * count) == size) {
            return Shape{cylinders, heads, count, sector};
          }
        }
      }
    }
  }
  return std::nullopt;
}

DiskMap plain_map(const Source& source, const Shape& shape) {
  DiskMap out;
  out.cylinders = shape.cylinders;
  out.sides = shape.sides;
  std::vector<std::uint8_t> sector(static_cast<std::size_t>(shape.size));
  for (int c = 0; c < shape.cylinders; ++c) {
    for (int side = 0; side < shape.sides; ++side) {
      MapTrack t;
      t.cylinder = c;
      t.side = side;
      t.number = c;
      const int index = c * shape.sides + side;
      for (int n = 0; n < shape.sectors; ++n) {
        MapSector s;
        s.track = c;
        s.head = side;
        s.number = shape.first + n;
        s.start = static_cast<double>(n) / shape.sectors;
        s.length = 0.94 / shape.sectors;
        const auto at = static_cast<std::uint64_t>(index * shape.sectors + n) * static_cast<std::uint64_t>(shape.size);
        s.has_data = at + sector.size() <= source.size(); // the image may stop after the last file
        if (s.has_data) {
          s.bytes = shape.size;
          s.at = at;
          s.data_ok = source.read(at, sector);
        }
        t.sectors.push_back(s);
      }
      out.tracks.push_back(std::move(t));
    }
  }
  return out;
}

// The 8050's and 8250's zones, which no other disk has.
DiskMap commodore_8050_map(const Source& source, int sides) {
  DiskMap out;
  out.cylinders = 77;
  out.sides = sides;
  std::uint64_t at = 0;
  std::vector<MapTrack> tracks;
  for (int side = 0; side < sides; ++side) {
    for (int track = 1; track <= 77; ++track) {
      MapTrack t;
      t.cylinder = track - 1;
      t.side = side;
      t.number = track + side * 77;
      const int count = track < 40 ? 29 : track < 54 ? 27 : track < 65 ? 25 : 23;
      for (int n = 0; n < count; ++n) {
        MapSector s;
        s.track = track + side * 77;
        s.head = side;
        s.number = n;
        s.start = static_cast<double>(n) / count;
        s.length = 0.94 / count;
        s.has_data = at + 256 <= source.size();
        if (s.has_data) {
          s.bytes = 256;
          s.at = at;
        }
        at += 256;
        t.sectors.push_back(s);
      }
      tracks.push_back(std::move(t));
    }
  }
  std::ranges::stable_sort(tracks, {}, [](const MapTrack& t) { return std::pair(t.cylinder, t.side); });
  out.tracks = std::move(tracks);
  return out;
}

// ---- what it comes to ----

// Marks the tracks that aren't as most are, and counts.
void sum_up(DiskMap& map) {
  std::map<std::pair<std::size_t, int>, int> shapes; // sectors, and the bytes in each: how many tracks are so
  bool zones = false;                                // Commodore's and Apple's: fewer sectors further in
  for (const auto& t : map.tracks) {
    if (!t.sectors.empty()) {
      ++shapes[{t.sectors.size(), t.sectors.front().bytes}];
    }
    zones = zones || t.sectors.size() == 21 || t.sectors.size() == 29;
  }
  const auto usual = shapes.empty()
                         ? std::pair<std::size_t, int>{}
                         : std::ranges::max_element(shapes, {}, [](const auto& s) { return s.second; })->first;
  for (auto& t : map.tracks) {
    if (!zones) {
      t.unusual = t.sectors.size() != usual.first ||
                  std::ranges::any_of(t.sectors, [&](const auto& s) { return s.bytes != usual.second; });
    } else if (map.sides == 1 || t.number <= 35) {
      const int whole = static_cast<int>(t.number);
      const bool small = usual.first <= 21;
      if (small && static_cast<int>(t.sectors.size()) != devices::gcr_sectors(whole)) {
        t.unusual = true;
      }
    }
    for (const auto& s : t.sectors) {
      ++map.sectors;
      map.bad += s.id_ok && s.data_ok ? 0 : 1;
      map.weak += s.weak ? 1 : 0;
      map.deleted += s.deleted ? 1 : 0;
      map.missing += s.has_data ? 0 : 1;
    }
  }
  const auto counted = [](int n, std::string_view what) { return std::format("{} {}{}", n, what, n == 1 ? "" : "s"); };
  map.about = counted(map.cylinders, "track") + ", " + counted(map.sides, "side");
  if (zones) {
    map.about += ", sectors of 256 bytes, more of them on the outer tracks";
  } else if (usual.first != 0) {
    map.about += std::format(", {} of {} bytes", counted(static_cast<int>(usual.first), "sector"), usual.second);
  }
}

} // namespace

DiskMap disk_map(const Medium& medium) {
  const auto* f = medium.format();
  if (f == nullptr || f->kind != Kind::Disk) {
    throw std::runtime_error("only a floppy disk has tracks to show");
  }
  // A recorded disk has its tracks to show even if nothing on them can be read.
  const bool flux = is_one_of(f->id, {"edsk", "dsk", "hfe",     "hxcmfm", "scp", "mfi", "ipf", "ctraw", "udi", "fdi",
                                      "td0",  "anadisk", "copyqm", "d88", "pc98fdi", "nfd",    "oric", "stx", "vdk",   "imd", "dim",
                                      "apd",  "jfd", "dmk",     "jv3",    "jv1",  "sad", "sdf",   "sbt"});
  if (medium.sectors == nullptr && (!flux || medium.data == nullptr)) {
    throw std::runtime_error("none of its sectors can be read");
  }
  if (medium.data == nullptr || (medium.sectors != nullptr && medium.sectors->size() > kLargestFloppy)) {
    throw std::runtime_error("a hard disk's tracks aren't shown: its drive keeps them to itself");
  }
  DiskMap out;
  const std::uint64_t size = medium.sectors != nullptr ? medium.sectors->size() : 0;
  if (is_one_of(f->id, {"g64", "g71", "p64", "c64nib", "nbz"})) {
    out = gcr_map(recorded_gcr(*f, *medium.data), true, f->id == "g71", size);
  } else if (f->id == "d64" || f->id == "d71") {
    out = gcr_map(devices::load_gcr_disk(*medium.data), false, f->id == "d71", size);
  } else if (f->id == "d80" || f->id == "d82") {
    out = commodore_8050_map(*medium.sectors, f->id == "d82" ? 2 : 1);
  } else if (is_one_of(f->id, {"woz", "nib"}) && size <= 163'840) {
    out = apple_map(devices::apple_disk::Image::load(*medium.data, f->id), size);
  } else if (flux) {
    const auto disk = recorded_disk(*f, *medium.data);
    const auto commodore = f->id == "ipf" && !medium.layout ? commodore_from_cells(disk) : std::nullopt;
    out = commodore ? gcr_map(*commodore, true, false, size) : flux_map(disk, medium.layout);
  } else if (const auto shape = shape_of(f->id, size, *medium.sectors, medium.layout)) {
    out = plain_map(*medium.sectors, *shape);
  } else {
    throw std::runtime_error("how its tracks are divided isn't known");
  }
  sum_up(out);
  return out;
}

} // namespace vitrine::media

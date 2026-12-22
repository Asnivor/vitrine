// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Commodore GCR, from the 1541's documented recording format (Commodore's 1541 user's and service material,
// "Inside Commodore DOS"): each nybble as five bits; a sector a sync (40 one bits), a header ($08, checksum,
// sector, track, ID, $0F $0F), a gap of $55, a sync, a data block ($07, 256 bytes, checksum, $00 $00), a gap. The
// D64 error codes as the format's description gives them (VICE's d64 documentation). G64 as its specification
// ("GCR-1541", by the CCS64 and VICE authors), and its double-sided G71 and the D71 as VICE's documentation gives
// them.

#include "devices/storage/floppy/media/gcr_disk.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kGcr[16] = {0x0A, 0x0B, 0x12, 0x13, 0x0E, 0x0F, 0x16, 0x17,
                                   0x09, 0x19, 0x1A, 0x1B, 0x0D, 0x1D, 0x1E, 0x15};

int gcr_value(int code) {
  for (int i = 0; i < 16; ++i) {
    if (kGcr[i] == code) {
      return i;
    }
  }
  return -1;
}

// Writes bytes (GCR or raw) to a track as bits.
class BitWriter {
public:
  explicit BitWriter(GcrDisk::Track& t) : t_(t) { t_.bits.clear(); }
  void byte(std::uint8_t b) {
    t_.bits.push_back(b);
    t_.bit_count += 8;
  }
  void bytes(std::span<const std::uint8_t> b) {
    for (const auto v : b) {
      byte(v);
    }
  }
  void fill(std::uint8_t b, int n) {
    for (int i = 0; i < n; ++i) {
      byte(b);
    }
  }
  // raw bytes GCR-encoded, four at a time
  void gcr(std::span<const std::uint8_t> raw) {
    for (std::size_t i = 0; i + 4 <= raw.size(); i += 4) {
      std::uint8_t out[5];
      gcr_encode4(raw.data() + i, out);
      bytes(out);
    }
  }
  [[nodiscard]] std::size_t size() const { return t_.bits.size(); }

private:
  GcrDisk::Track& t_;
};

constexpr std::size_t kD64Sizes35 = 683, kD64Sizes40 = 768, kD71Sectors = 1366;

int sector_offset(int track) {
  int n = 0;
  for (int t = 1; t < track; ++t) {
    n += gcr_sectors(t);
  }
  return n;
}

} // namespace

int gcr_zone(int track) { return track <= 17 ? 3 : track <= 24 ? 2 : track <= 30 ? 1 : 0; }

int gcr_sectors(int track) {
  static constexpr int kSectors[4] = {17, 18, 19, 21};
  return kSectors[gcr_zone(track)];
}

int gcr_track_bytes(int track) {
  static constexpr int kBytes[4] = {6250, 6666, 7142, 7692};
  return kBytes[gcr_zone(track)];
}

void gcr_encode4(const std::uint8_t in[4], std::uint8_t out[5]) {
  std::uint64_t bits = 0;
  for (int i = 0; i < 4; ++i) {
    bits = bits << 5 | kGcr[in[i] >> 4];
    bits = bits << 5 | kGcr[in[i] & 0x0F];
  }
  for (int i = 0; i < 5; ++i) {
    out[i] = static_cast<std::uint8_t>(bits >> (32 - 8 * i));
  }
}

bool gcr_decode5(const std::uint8_t in[5], std::uint8_t out[4]) {
  std::uint64_t bits = 0;
  for (int i = 0; i < 5; ++i) {
    bits = bits << 8 | in[i];
  }
  bool ok = true;
  for (int i = 0; i < 4; ++i) {
    const int hi = gcr_value(static_cast<int>((bits >> (35 - 10 * i)) & 0x1F));
    const int lo = gcr_value(static_cast<int>((bits >> (30 - 10 * i)) & 0x1F));
    ok = ok && hi >= 0 && lo >= 0;
    out[i] = static_cast<std::uint8_t>((hi < 0 ? 0 : hi) << 4 | (lo < 0 ? 0 : lo));
  }
  return ok;
}

bool gcr_decode_block(const std::uint8_t in[325], std::uint8_t out[260]) {
  bool ok = true;
  for (int k = 0; k < 64; ++k) {
    ok = gcr_decode5(in + k * 5, out + k * 4) && ok;
  }
  gcr_decode5(in + 320, out + 256);
  // the last group's first four codes (the last data byte and the checksum)
  std::uint64_t bits = 0;
  for (int i = 0; i < 5; ++i) {
    bits = bits << 8 | in[320 + i];
  }
  for (int i = 0; i < 4; ++i) {
    ok = ok && gcr_value(static_cast<int>((bits >> (35 - 5 * i)) & 0x1F)) >= 0;
  }
  return ok;
}

bool is_d64(std::span<const std::uint8_t> data) {
  const auto n = data.size();
  return n == kD64Sizes35 * 256 || n == kD64Sizes35 * 257 || n == kD64Sizes40 * 256 || n == kD64Sizes40 * 257 ||
         n == 714 * 256 || n == 714 * 257 || is_d71(data);  // (and 42 tracks: 802 sectors)
}

namespace {

// One track as the 1541's (or 1571's) FORMAT writes it: `sectors` the image's bytes from the track's first sector
// on, `errors` its error bytes (or null), `t` the track number its headers carry, `zone_track` the physical track
// (1-42: its speed zone and sector count).
void write_track(GcrDisk::Track& track, const std::uint8_t* sectors, const std::uint8_t* errors, int t,
                 int zone_track, std::uint8_t id1, std::uint8_t id2) {
  track.zone = static_cast<std::uint8_t>(gcr_zone(zone_track));
  track.bit_count = 0;
  BitWriter w(track);
  const int count = gcr_sectors(zone_track);
  const int total = gcr_track_bytes(zone_track);
  const int gap = (total - count * 354) / count;  // between sectors
  for (int s = 0; s < count; ++s) {
    const std::uint8_t error = errors != nullptr ? errors[s] : 1;
    const std::uint8_t* sector = sectors + static_cast<std::size_t>(s) * 256;
    // the header: $08, checksum, sector, track, ID2, ID1, $0F, $0F
    std::uint8_t hdr[8] = {0x08, 0, static_cast<std::uint8_t>(s), static_cast<std::uint8_t>(t), id2, id1, 0x0F, 0x0F};
    if (error == 0x0B) {
      hdr[4] ^= 0xFF;  // 29: the ID doesn't match
    }
    hdr[1] = static_cast<std::uint8_t>(hdr[2] ^ hdr[3] ^ hdr[4] ^ hdr[5]);
    if (error == 0x09) {
      hdr[1] ^= 0xFF;  // 27: the header's checksum is wrong
    }
    if (error == 0x02) {
      hdr[0] = 0x00;  // 20: no header found
    }
    // the data block: $07, 256 bytes, checksum, $00, $00
    std::uint8_t block[260];
    block[0] = error == 0x04 ? 0x00 : 0x07;  // 22: no data block
    std::memcpy(block + 1, sector, 256);
    std::uint8_t sum = 0;
    for (int i = 0; i < 256; ++i) {
      sum ^= sector[i];
    }
    block[257] = error == 0x05 ? static_cast<std::uint8_t>(sum ^ 0xFF) : sum;  // 23: the checksum is wrong
    block[258] = block[259] = 0x00;
    const std::uint8_t sync = error == 0x03 ? 0x55 : 0xFF;  // 21: no sync
    w.fill(sync, 5);
    w.gcr(std::span(hdr, 8));
    w.fill(0x55, 9);
    w.fill(sync, 5);
    w.gcr(std::span(block, 260));
    w.fill(0x55, gap);
  }
  w.fill(0x55, total - static_cast<int>(w.size()));
}

} // namespace

GcrDisk load_d64(std::span<const std::uint8_t> data) {
  const auto n = data.size();
  int tracks = 0;
  std::size_t sectors = 0;
  bool errors = false;
  for (const auto& [t, s] : {std::pair{35, kD64Sizes35}, std::pair{40, kD64Sizes40}, std::pair{42, std::size_t{802}},
                            std::pair{70, kD71Sectors}}) {
    if (n == s * 256 || n == s * 257) {
      tracks = t;
      sectors = s;
      errors = n == s * 257;
    }
  }
  if (tracks == 0) {
    throw GcrFormatError("Not a D64 image: " + std::to_string(n) + " bytes is no D64's size.");
  }
  GcrDisk disk;
  disk.double_sided = tracks == 70;
  // the disk ID, from the BAM (track 18 sector 0, bytes $A2 and $A3)
  const std::size_t bam = static_cast<std::size_t>(sector_offset(18)) * 256;
  const std::uint8_t id1 = data[bam + 0xA2], id2 = data[bam + 0xA3];
  for (int t = 1; t <= tracks; ++t) {
    const bool back = disk.double_sided && t > 35;
    const int physical = back ? t - 35 : t;
    const auto first =
        static_cast<std::size_t>((back ? static_cast<int>(kD64Sizes35) : 0) + sector_offset(physical));
    auto& track = (back ? disk.second_side : disk.tracks)[static_cast<std::size_t>((physical - 1) * 2)];
    write_track(track, data.data() + first * 256, errors ? data.data() + sectors * 256 + first : nullptr, t,
                physical, id1, id2);
  }
  return disk;
}

bool is_d71(std::span<const std::uint8_t> data) {
  return data.size() == kD71Sectors * 256 || data.size() == kD71Sectors * 257;
}

bool is_g64(std::span<const std::uint8_t> data) {
  return data.size() >= 12 && (std::memcmp(data.data(), "GCR-1541", 8) == 0 || is_g71(data));
}

bool is_g71(std::span<const std::uint8_t> data) {
  return data.size() >= 12 && std::memcmp(data.data(), "GCR-1571", 8) == 0;
}

GcrDisk load_g64(std::span<const std::uint8_t> data) {
  if (!is_g64(data)) {
    throw GcrFormatError("Not a G64 image (no GCR-1541 or GCR-1571 signature).");
  }
  const int count = data[9];
  const std::size_t tables = 12;
  if (tables + static_cast<std::size_t>(count) * 8 > data.size()) {
    throw GcrFormatError("The G64 image is cut short.");
  }
  const auto le32 = [&](std::size_t at) {
    return static_cast<std::uint32_t>(data[at] | data[at + 1] << 8 | data[at + 2] << 16) |
           static_cast<std::uint32_t>(data[at + 3]) << 24;
  };
  GcrDisk disk;
  disk.double_sided = is_g71(data);
  for (int h = 0; h < count && h < GcrDisk::kHalfTracks * (disk.double_sided ? 2 : 1); ++h) {
    const std::uint32_t offset = le32(tables + static_cast<std::size_t>(h) * 4);
    const std::uint32_t speed = le32(tables + static_cast<std::size_t>(count) * 4 + static_cast<std::size_t>(h) * 4);
    const int half = h % GcrDisk::kHalfTracks;
    auto& track = (h < GcrDisk::kHalfTracks ? disk.tracks : disk.second_side)[static_cast<std::size_t>(half)];
    track.zone = static_cast<std::uint8_t>(speed <= 3 ? speed : gcr_zone(half / 2 + 1));
    if (offset == 0) {
      continue;
    }
    if (offset + 2 > data.size()) {
      throw GcrFormatError("A G64 track lies past the image's end.");
    }
    const std::size_t length = static_cast<std::size_t>(data[offset] | data[offset + 1] << 8);
    if (offset + 2 + length > data.size()) {
      throw GcrFormatError("A G64 track runs past the image's end.");
    }
    track.bits.assign(data.begin() + offset + 2, data.begin() + offset + 2 + static_cast<std::ptrdiff_t>(length));
    track.bit_count = static_cast<std::uint32_t>(length * 8);
  }
  return disk;
}

GcrDisk load_gcr_disk(std::span<const std::uint8_t> data) {
  auto disk = is_g64(data) ? load_g64(data) : load_d64(data);
  disk.pristine = std::make_shared<const std::array<GcrDisk::Track, GcrDisk::kHalfTracks>>(disk.tracks);
  if (disk.double_sided) {
    disk.pristine_second_side =
        std::make_shared<const std::array<GcrDisk::Track, GcrDisk::kHalfTracks>>(disk.second_side);
  }
  return disk;
}

namespace {

// A track's sectors as the DOS would read them: each header's sector (its track number `t`), then the data block
// after it. `count` sectors of 256 bytes; those that can't be read are left zero (found false).
// Returns false if a header or block found had a wrong checksum, which the sectors alone don't tell.
bool read_track_sectors(const GcrDisk::Track& track, int t, int count, std::uint8_t* sectors, std::vector<bool>& found) {
  found.assign(static_cast<std::size_t>(count), false);
  if (track.bit_count < 1000) {
    return true;
  }
  bool sound = true;
  const std::uint32_t n = track.bit_count;
  // `count` bytes starting at bit `at`
  const auto read = [&](std::uint32_t at, std::uint8_t* out, int bytes) {
    for (int i = 0; i < bytes; ++i) {
      std::uint8_t b = 0;
      for (int k = 0; k < 8; ++k) {
        b = static_cast<std::uint8_t>(b << 1 | (track.bit((at + static_cast<std::uint32_t>(i * 8 + k)) % n) ? 1 : 0));
      }
      out[i] = b;
    }
  };
  int ones = 0;
  int pending_sector = -1;
  for (std::uint32_t i = 0; i < n + 400; ++i) {
    if (track.bit(i % n)) {
      ++ones;
      continue;
    }
    const bool after_sync = ones >= 10;
    ones = 0;
    if (!after_sync) {
      continue;
    }
    // a sync ended: the block begins at this bit
    std::uint8_t g[10], raw[8];
    read(i, g, 10);
    if (!gcr_decode5(g, raw) || !gcr_decode5(g + 5, raw + 4)) {
      continue;
    }
    if (raw[0] == 0x08) {
      pending_sector = raw[2] < count && raw[3] == t ? raw[2] : -1;
      sound = sound && raw[1] == (raw[2] ^ raw[3] ^ raw[4] ^ raw[5]);
    } else if (raw[0] == 0x07 && pending_sector >= 0) {
      std::uint8_t gb[325], data[260];
      read(i, gb, 325);
      if (gcr_decode_block(gb, data)) {
        std::memcpy(sectors + static_cast<std::size_t>(pending_sector) * 256, data + 1, 256);
        found[static_cast<std::size_t>(pending_sector)] = true;
        std::uint8_t sum = 0;
        for (int k = 1; k <= 256; ++k) {
          sum ^= data[k];
        }
        sound = sound && sum == data[257];
      }
      pending_sector = -1;
    }
  }
  return sound;
}

} // namespace

std::vector<std::uint8_t> to_d64(const GcrDisk& disk) {
  // each track's sectors, found by their headers
  std::vector<std::vector<std::uint8_t>> sectors_of(43);
  int last = 35;
  for (int t = 1; t <= 42; ++t) {
    auto& sectors = sectors_of[static_cast<std::size_t>(t)];
    sectors.assign(static_cast<std::size_t>(gcr_sectors(t)) * 256, 0);
    std::vector<bool> found;
    read_track_sectors(disk.tracks[static_cast<std::size_t>((t - 1) * 2)], t, gcr_sectors(t), sectors.data(), found);
    if (t > 35 && std::ranges::any_of(found, [](bool f) { return f; })) {
      last = std::max(last, 40);
    }
  }
  std::vector<std::uint8_t> out;
  for (int t = 1; t <= last; ++t) {
    out.insert(out.end(), sectors_of[static_cast<std::size_t>(t)].begin(), sectors_of[static_cast<std::size_t>(t)].end());
  }
  return out;
}

bool sectors_all_read(const GcrDisk& disk) {
  std::array<std::uint8_t, 21 * 256> sectors{};
  for (int side = 0; side < (disk.double_sided ? 2 : 1); ++side) {
    const auto& tracks = side == 0 ? disk.tracks : disk.second_side;
    for (int physical = 1; physical <= (disk.double_sided ? 35 : 42); ++physical) {
      std::vector<bool> found;
      const bool sound = read_track_sectors(tracks[static_cast<std::size_t>((physical - 1) * 2)], physical + 35 * side, gcr_sectors(physical),
                         sectors.data(), found);
      const auto count = std::ranges::count(found, true);
      if (!sound || (count != gcr_sectors(physical) && (physical <= 35 || count != 0))) {
        return false;
      }
    }
  }
  return true;
}

std::vector<std::uint8_t> to_d71(const GcrDisk& disk) {
  std::vector<std::uint8_t> out;
  for (int side = 0; side < 2; ++side) {
    const auto& tracks = side == 0 ? disk.tracks : disk.second_side;
    for (int physical = 1; physical <= 35; ++physical) {
      std::vector<std::uint8_t> sectors(static_cast<std::size_t>(gcr_sectors(physical)) * 256, 0);
      std::vector<bool> found;
      if (side == 0 || disk.double_sided) {
        read_track_sectors(tracks[static_cast<std::size_t>((physical - 1) * 2)], physical + 35 * side,
                           gcr_sectors(physical), sectors.data(), found);
      }
      out.insert(out.end(), sectors.begin(), sectors.end());
    }
  }
  return out;
}

std::vector<std::uint8_t> to_g64(const GcrDisk& disk) {
  const bool both = disk.double_sided;
  const int count = GcrDisk::kHalfTracks * (both ? 2 : 1);
  const auto track_of = [&](int h) -> const GcrDisk::Track& {
    return h < GcrDisk::kHalfTracks ? disk.tracks[static_cast<std::size_t>(h)]
                                    : disk.second_side[static_cast<std::size_t>(h - GcrDisk::kHalfTracks)];
  };
  std::size_t max_size = 7928;  // the usual, for a 1541's longest track and some slack
  for (int h = 0; h < count; ++h) {
    max_size = std::max<std::size_t>(max_size, (track_of(h).bit_count + 7) / 8);
  }
  std::vector<std::uint8_t> out(12 + static_cast<std::size_t>(count) * 8, 0);
  std::memcpy(out.data(), both ? "GCR-1571" : "GCR-1541", 8);
  out[8] = 0;  // version
  out[9] = static_cast<std::uint8_t>(count);
  out[10] = static_cast<std::uint8_t>(max_size & 0xFF);
  out[11] = static_cast<std::uint8_t>(max_size >> 8);
  const auto le32 = [&](std::size_t at, std::uint32_t v) {
    for (int k = 0; k < 4; ++k) {
      out[at + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v >> (8 * k));
    }
  };
  for (int h = 0; h < count; ++h) {
    const auto& t = track_of(h);
    le32(12 + static_cast<std::size_t>(count + h) * 4, t.zone);  // the speed zone, whether or not there's a track
    if (t.bit_count == 0) {
      continue;
    }
    le32(12 + static_cast<std::size_t>(h) * 4, static_cast<std::uint32_t>(out.size()));
    const std::size_t length = (t.bit_count + 7) / 8;
    out.push_back(static_cast<std::uint8_t>(length & 0xFF));
    out.push_back(static_cast<std::uint8_t>(length >> 8));
    out.insert(out.end(), t.bits.begin(), t.bits.begin() + static_cast<std::ptrdiff_t>(length));
    out.resize(out.size() + (max_size - length), 0);
  }
  return out;
}

void GcrDisk::sync_writes(emu::StateArchive& ar) {
  if (ar.is_reading()) {
    ++changes;
  }
  ar.section("GcrDisk", 1, [&] {
    ar.sync("write_protected", write_protected);
    ar.sync("dirty", dirty);
    if (!dirty) {
      if (ar.is_reading() && pristine) {
        tracks = *pristine;
      }
      if (ar.is_reading() && pristine_second_side) {
        second_side = *pristine_second_side;
      }
      return;
    }
    const auto side = [&](std::array<Track, kHalfTracks>& side_tracks) {
      for (auto& t : side_tracks) {
        ar.sync("bit_count", t.bit_count);
        ar.sync("zone", t.zone);
        if (ar.is_reading()) {
          ar.sync_vector("bits", t.bits);
        } else {
          auto bits = t.bits;
          ar.sync_vector("bits", bits);
        }
      }
    };
    side(tracks);
    if (double_sided) {
      side(second_side);
    }
  });
}

} // namespace vitrine::devices

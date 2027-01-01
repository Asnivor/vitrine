// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The sector-image formats: raw sectors, TR-DOS .trd and .scl, and the .udi and .fdi containers.

#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/anadisk/anadisk.h"
#include "devices/storage/floppy/formats/copyqm/copyqm.h"
#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/flex_dsk/flex_dsk.h"
#include "devices/storage/floppy/formats/imd/imd.h"
#include "devices/storage/floppy/formats/pc98/pc98_formats.h"
#include "devices/storage/floppy/formats/sorcerer/sorcerer_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <cctype>

namespace vitrine::devices {

namespace {

int le16(std::span<const std::uint8_t> d, std::size_t o) { return d[o] | (d[o + 1] << 8); }
int le32(std::span<const std::uint8_t> d, std::size_t o) {
  return static_cast<int>(static_cast<std::uint32_t>(d[o]) | (static_cast<std::uint32_t>(d[o + 1]) << 8) |
                          (static_cast<std::uint32_t>(d[o + 2]) << 16) | (static_cast<std::uint32_t>(d[o + 3]) << 24));
}

// Copies what is there, leaving the rest zero.
std::vector<std::uint8_t> take(std::span<const std::uint8_t> d, std::int64_t at, std::size_t size) {
  std::vector<std::uint8_t> out(size);
  if (at >= 0 && static_cast<std::size_t>(at) < d.size()) {
    const auto n = std::min(size, d.size() - static_cast<std::size_t>(at));
    std::copy_n(d.begin() + at, n, out.begin());
  }
  return out;
}

constexpr std::size_t kTrdInfo = 8 * 256; // the disk-info sector: track 0, sector 9

} // namespace

FluxDisk flux_from_raw_sectors(std::span<const std::uint8_t> d, const DiskGeometry& g) {
  if (g.cylinders <= 0 || g.sectors_per_track <= 0 || g.sector_size <= 0) {
    throw DiskFormatError("invalid disk geometry");
  }
  int n = 0;
  while ((128 << n) < g.sector_size && n < 7) {
    ++n;
  }
  FluxDisk disk;
  std::int64_t pos = 0;
  for (int cyl = 0; cyl < g.cylinders; ++cyl) {
    for (int head = 0; head < g.heads; ++head) {
      std::vector<TrackSector> secs;
      for (int s = 0; s < g.sectors_per_track; ++s) {
        TrackSector ts;
        ts.c = static_cast<std::uint8_t>(g.first_cylinder_id + cyl);
        ts.h = static_cast<std::uint8_t>(head);
        ts.r = static_cast<std::uint8_t>(g.first_sector_id + s);
        ts.n = static_cast<std::uint8_t>(n);
        ts.data = take(d, pos, static_cast<std::size_t>(g.sector_size));
        pos += g.sector_size;
        secs.push_back(std::move(ts));
      }
      disk.set_track(cyl, head, g.fm ? fm_format::build_standard_track(secs, g.gap3, g.index_gap)
                                     : mfm_format::build_standard_track(secs, g.gap3, g.index_gap));
    }
  }
  return disk;
}

bool is_trd(std::span<const std::uint8_t> d) {
  if (d.size() < 9 * 256 || d.size() % 256 != 0) {
    return false;
  }
  const auto type = d[kTrdInfo + 0xE3];
  return d[kTrdInfo + 0xE7] == 0x10 && type >= 0x16 && type <= 0x19;
}

bool is_mgt_size(std::span<const std::uint8_t> d) { return d.size() == 80u * 2u * 10u * 512u; }

FluxDisk flux_from_mgt(std::span<const std::uint8_t> d, bool side_by_side_order) {
  if (!is_mgt_size(d)) {
    throw DiskFormatError("an MGT disk image is 819200 bytes (80 tracks, two sides, ten 512-byte sectors)");
  }
  const auto g = DiskGeometry::mgt();
  if (!side_by_side_order) {
    return flux_from_raw_sectors(d, g); // .mgt: cylinder by cylinder, side 0 then 1
  }
  // .img: side 0's 80 tracks, then side 1's: reordered to the .mgt order
  constexpr std::size_t kTrack = 10 * 512;
  std::vector<std::uint8_t> mgt(d.size());
  for (std::size_t c = 0; c < 80; ++c) {
    for (std::size_t h = 0; h < 2; ++h) {
      const auto from = (h * 80 + c) * kTrack;
      const auto to = (c * 2 + h) * kTrack;
      std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(from), kTrack, mgt.begin() + static_cast<std::ptrdiff_t>(to));
    }
  }
  return flux_from_raw_sectors(mgt, g);
}

std::vector<std::uint8_t> mgt_from_flux(const FluxDisk& disk, bool side_by_side_order) {
  constexpr std::size_t kTrack = 10 * 512;
  std::vector<std::uint8_t> out(80 * 2 * kTrack, 0);
  WeakBitRng rng;
  for (int c = 0; c < 80; ++c) {
    for (int h = 0; h < 2; ++h) {
      const auto track = disk.track(c, h);
      if (!track) {
        continue;
      }
      const auto base =
          (side_by_side_order ? static_cast<std::size_t>(h * 80 + c) : static_cast<std::size_t>(c * 2 + h)) * kTrack;
      for (const auto& s : mfm_format::decode_sectors(*track, rng)) {
        if (s.r >= 1 && s.r <= 10 && s.has_data) {
          const auto at = base + static_cast<std::size_t>(s.r - 1) * 512;
          std::copy_n(s.data.begin(), std::min<std::size_t>(512, s.data.size()),
                      out.begin() + static_cast<std::ptrdiff_t>(at));
        }
      }
    }
  }
  return out;
}

bool is_opd_size(std::span<const std::uint8_t> d) { return d.size() == 40 * 18 * 256 || d.size() == 2 * 40 * 18 * 256; }

FluxDisk flux_from_opd(std::span<const std::uint8_t> d) {
  constexpr std::size_t kTrack = 18 * 256;
  if (!is_opd_size(d)) {
    throw DiskFormatError("an Opus disk image is 180K or 360K");
  }
  const int heads = d.size() == 2 * 40 * kTrack ? 2 : 1;
  // the raw order here is cylinder by cylinder, its sides together
  std::vector<std::uint8_t> raw;
  raw.reserve(d.size());
  for (std::size_t c = 0; c < 40; ++c) {
    for (std::size_t h = 0; h < static_cast<std::size_t>(heads); ++h) {
      const auto at = (h * 40 + c) * kTrack;
      raw.insert(raw.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                 d.begin() + static_cast<std::ptrdiff_t>(at + kTrack));
    }
  }
  return flux_from_raw_sectors(raw, DiskGeometry{40, heads, 18, 256, 0, 22});
}

std::vector<std::uint8_t> opd_from_flux(const FluxDisk& disk) {
  constexpr std::size_t kTrack = 18 * 256;
  const int heads = disk.sides() > 1 ? 2 : 1;
  std::vector<std::uint8_t> out(static_cast<std::size_t>(heads) * 40 * kTrack, 0);
  WeakBitRng rng;
  for (int h = 0; h < heads; ++h) {
    for (int c = 0; c < 40; ++c) {
      const auto track = disk.track(c, h);
      if (!track) {
        continue;
      }
      const auto base = (static_cast<std::size_t>(h) * 40 + static_cast<std::size_t>(c)) * kTrack;
      for (const auto& s : mfm_format::decode_sectors(*track, rng)) {
        if (s.r <= 17 && s.has_data) {
          std::copy_n(s.data.begin(), std::min<std::size_t>(256, s.data.size()),
                      out.begin() + static_cast<std::ptrdiff_t>(base + static_cast<std::size_t>(s.r) * 256));
        }
      }
    }
  }
  return out;
}

namespace {

// A D40/D80 boot sector's geometry: sides, cylinders, sectors a track (0 sides if it makes no sense).
struct D80Geometry {
  int sides = 0;
  int cylinders = 0;
  int sectors = 0;
};

D80Geometry d80_geometry(const std::uint8_t* boot) {
  D80Geometry g{(boot[0xB1] & 0x10) != 0 ? 2 : 1, boot[0xB2], boot[0xB3]};
  if (g.cylinders < 1 || g.cylinders > 83 || g.sectors < 1 || g.sectors > 127) {
    return {};
  }
  return g;
}

} // namespace

bool is_d80_image(std::span<const std::uint8_t> d) {
  if (d.size() < 0xB4) {
    return false;
  }
  const auto g = d80_geometry(d.data());
  return g.sides != 0 && d.size() == static_cast<std::size_t>(g.sides * g.cylinders * g.sectors) * 512;
}

FluxDisk flux_from_d80(std::span<const std::uint8_t> d) {
  if (!is_d80_image(d)) {
    throw DiskFormatError("a D40/D80 disk image's size is the geometry its boot sector gives");
  }
  const auto g = d80_geometry(d.data());
  // MGT's gap 3 for ten sectors (Fuse's GAP_MGT_PLUSD); fewer sectors leave more room
  return flux_from_raw_sectors(d, DiskGeometry{g.cylinders, g.sides, g.sectors, 512, 1, g.sectors > 10 ? 10 : 24});
}

std::vector<std::uint8_t> d80_from_flux(const FluxDisk& disk) {
  WeakBitRng rng;
  // the geometry from the boot sector (track 0, side 0, sector 1), else an 80-track two-sided disk's
  D80Geometry g{2, 80, 10};
  if (const auto t0 = disk.track(0, 0)) {
    for (const auto& s : mfm_format::decode_sectors(*t0, rng)) {
      if (s.r == 1 && s.has_data && s.data.size() >= 0xB4) {
        if (const auto b = d80_geometry(s.data.data()); b.sides != 0) {
          g = b;
        }
      }
    }
  }
  const std::size_t track_bytes = static_cast<std::size_t>(g.sectors) * 512;
  std::vector<std::uint8_t> out(static_cast<std::size_t>(g.cylinders * g.sides) * track_bytes, 0);
  for (int c = 0; c < g.cylinders; ++c) {
    for (int h = 0; h < g.sides; ++h) {
      const auto track = disk.track(c, h);
      if (!track) {
        continue;
      }
      const auto base = static_cast<std::size_t>(c * g.sides + h) * track_bytes;
      for (const auto& s : mfm_format::decode_sectors(*track, rng)) {
        if (s.r >= 1 && s.r <= g.sectors && s.has_data) {
          std::copy_n(s.data.begin(), std::min<std::size_t>(512, s.data.size()),
                      out.begin() + static_cast<std::ptrdiff_t>(base + static_cast<std::size_t>(s.r - 1) * 512));
        }
      }
    }
  }
  return out;
}

std::optional<WrittenDisk> write_disk_image(const FluxDisk& disk, std::string_view name, std::string_view fallback) {
  std::string ext;
  if (const auto dot = name.find_last_of('.'); dot != std::string_view::npos) {
    for (const char c : name.substr(dot + 1)) {
      ext += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
  }
  const auto as = [&](const std::string& e) -> std::optional<WrittenDisk> {
    if (e == "2d") {
      return WrittenDisk{sharp_2d_from_flux(disk), "2d"};
    }
    if (e == "d88") {
      return WrittenDisk{d88_from_flux(disk), "d88"};
    }
    if (e == "dsk") {
      return WrittenDisk{edsk_from_flux(disk), "dsk"};
    }
    if (e == "trd" || e == "scl") {
      return checked_disk(disk, trd_from_flux(disk), "trd", flux_from_trd);
    }
    if (e == "mgt") {
      return checked_disk(disk, mgt_from_flux(disk, false), "mgt", [](auto d) { return flux_from_mgt(d, false); });
    }
    if (e == "img") {
      return checked_disk(disk, mgt_from_flux(disk, true), "img", [](auto d) { return flux_from_mgt(d, true); });
    }
    if (e == "imd") {
      return checked_disk(disk, imd_from_flux(disk), "imd", flux_from_imd);
    }
    if (e == "opd" || e == "opu") {
      return checked_disk(disk, opd_from_flux(disk), e, flux_from_opd);
    }
    if (e == "d80" || e == "d40") {
      return checked_disk(disk, d80_from_flux(disk), e, flux_from_d80);
    }
    if (e == "flex") {
      return WrittenDisk{flex_from_flux(disk), "dsk"};
    }
    if (e == "d81") {
      return checked_disk(disk, to_d81(disk), "d81", load_d81);
    }
    if (e == "ssd" || e == "dsd" || e == "adf" || e == "ads" || e == "adm" || e == "adl") {
      return checked_disk(disk, acorn_disc_from_flux(disk, "x." + e), e,
                          [&e](auto d) { return load_acorn_disc("x." + e, d); });
    }
    return std::nullopt;
  };
  if (auto captured = written_capture(disk, name)) {
    return captured;
  }
  auto written = as(ext);
  if (written && !written->converted && !written->image.empty()) {
    return written;
  }
  // The machine's own format, perhaps a roomier one than the file's (two sides).
  std::string f(fallback);
  if (f == "ssd" && disk.sides() > 1) {
    f = "dsd";
  }
  if (auto own = as(f); own && (!written || (!own->converted && !own->image.empty()))) {
    own->converted = own->converted || written.has_value();
    return own;
  }
  return written;
}

std::vector<std::uint8_t> trd_from_flux(const FluxDisk& disk) {
  constexpr std::size_t kTrack = 16 * 256;
  const int sides = std::max(1, std::min(2, disk.sides()));
  std::vector<std::uint8_t> out(static_cast<std::size_t>(disk.cylinders() * sides) * kTrack, 0);
  WeakBitRng rng;
  for (int c = 0; c < disk.cylinders(); ++c) {
    for (int h = 0; h < sides; ++h) {
      const auto track = disk.track(c, h);
      if (!track) {
        continue;
      }
      const auto base = static_cast<std::size_t>(c * sides + h) * kTrack;
      for (const auto& s : mfm_format::decode_sectors(*track, rng)) {
        if (s.r >= 1 && s.r <= 16 && s.has_data) {
          const auto at = base + static_cast<std::size_t>(s.r - 1) * 256;
          std::copy_n(s.data.begin(), std::min<std::size_t>(256, s.data.size()),
                      out.begin() + static_cast<std::ptrdiff_t>(at));
        }
      }
    }
  }
  return out;
}

FluxDisk flux_from_trd(std::span<const std::uint8_t> d) {
  auto g = DiskGeometry::trdos();
  if (d.size() > kTrdInfo + 0xE3) {
    switch (d[kTrdInfo + 0xE3]) {
    case 0x16:
      g.cylinders = 80;
      g.heads = 2;
      break;
    case 0x17:
      g.cylinders = 40;
      g.heads = 2;
      break;
    case 0x18:
      g.cylinders = 80;
      g.heads = 1;
      break;
    case 0x19:
      g.cylinders = 40;
      g.heads = 1;
      break;
    default:
      break;
    }
  }
  return flux_from_raw_sectors(d, g);
}

bool is_scl(std::span<const std::uint8_t> d) {
  static constexpr std::uint8_t kSig[] = {'S', 'I', 'N', 'C', 'L', 'A', 'I', 'R'};
  return d.size() >= 9 && std::equal(std::begin(kSig), std::end(kSig), d.begin());
}

// An SCL is a TR-DOS catalogue (14-byte entries) and the files back to back; rebuilt here as a
// TRD with the files from track 1 and the directory and disk-info sector filled in.
std::vector<std::uint8_t> scl_to_trd(std::span<const std::uint8_t> d) {
  if (!is_scl(d)) {
    throw DiskFormatError("this is not an SCL file");
  }
  constexpr std::size_t kSclEntry = 14, kTrdEntry = 16, kSector = 256, kPerTrack = 16;
  const int n = d[8];
  const std::size_t cat = 9;
  std::size_t data = cat + static_cast<std::size_t>(n) * kSclEntry;
  std::size_t total = 0;
  for (int i = 0; i < n; ++i) {
    const std::size_t e = cat + static_cast<std::size_t>(i) * kSclEntry;
    if (e + kSclEntry > d.size()) {
      break;
    }
    total += d[e + 13];
  }
  std::vector<std::uint8_t> trd((kPerTrack + total) * kSector);
  std::size_t sector = kPerTrack; // the first file starts at track 1, sector 0
  for (int i = 0; i < n; ++i) {
    const std::size_t e = cat + static_cast<std::size_t>(i) * kSclEntry;
    if (e + kSclEntry > d.size()) {
      break;
    }
    const std::size_t dst = static_cast<std::size_t>(i) * kTrdEntry;
    std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(e), kSclEntry, trd.begin() + static_cast<std::ptrdiff_t>(dst));
    trd[dst + 14] = static_cast<std::uint8_t>(sector % kPerTrack);
    trd[dst + 15] = static_cast<std::uint8_t>(sector / kPerTrack);
    const std::size_t secs = d[e + 13];
    const std::size_t bytes = secs * kSector;
    if (data < d.size()) {
      const auto avail = std::min(bytes, d.size() - data);
      std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(data), avail,
                  trd.begin() + static_cast<std::ptrdiff_t>(sector * kSector));
    }
    data += bytes;
    sector += secs;
  }
  trd[kTrdInfo + 0xE1] = static_cast<std::uint8_t>(sector % kPerTrack); // first free sector
  trd[kTrdInfo + 0xE2] = static_cast<std::uint8_t>(sector / kPerTrack); // first free track
  trd[kTrdInfo + 0xE3] = 0x16;                                          // 80 tracks, double sided
  trd[kTrdInfo + 0xE4] = static_cast<std::uint8_t>(n);                  // files
  const int free_sectors = 80 * 2 * static_cast<int>(kPerTrack) - static_cast<int>(sector);
  trd[kTrdInfo + 0xE5] = static_cast<std::uint8_t>(free_sectors & 0xFF);
  trd[kTrdInfo + 0xE6] = static_cast<std::uint8_t>((free_sectors >> 8) & 0xFF);
  trd[kTrdInfo + 0xE7] = 0x10;                                                      // TR-DOS marker
  std::fill_n(trd.begin() + static_cast<std::ptrdiff_t>(kTrdInfo + 0xF5), 8, 0x20); // blank label
  return trd;
}

FluxDisk flux_from_scl(std::span<const std::uint8_t> d) { return flux_from_trd(scl_to_trd(d)); }

bool is_udi(std::span<const std::uint8_t> d) {
  return d.size() >= 16 && (d[0] == 'U' || d[0] == 'u') && (d[1] == 'D' || d[1] == 'd') &&
         (d[2] == 'I' || d[2] == 'i') && d[3] == '!' && d[0x08] == 0;
}

// UDI v1.0: per track a type, a length, the bytes, and a bitmap marking the A1/C2 sync bytes.
FluxDisk flux_from_udi(std::span<const std::uint8_t> d) {
  if (!is_udi(d)) {
    throw DiskFormatError("this is not a UDI file");
  }
  if (d[0] == 'u') {
    throw DiskFormatError("compressed UDI files are not supported");
  }
  const int tracks = d[0x09] + 1;
  const int sides = d[0x0A] + 1;
  std::size_t pos = 0x10 + static_cast<std::size_t>(le32(d, 0x0C));
  FluxDisk disk;
  for (int t = 0; t < tracks * sides; ++t) {
    if (pos + 3 > d.size()) {
      break;
    }
    ++pos; // track type (MFM)
    const auto tlen = static_cast<std::size_t>(le16(d, pos));
    pos += 2;
    const std::size_t clen = (tlen + 7) / 8;
    if (tlen == 0 || pos + tlen + clen > d.size()) {
      pos += tlen + clen;
      continue;
    }
    MfmTrackWriter w;
    for (std::size_t i = 0; i < tlen; ++i) {
      const auto b = d[pos + i];
      const bool marker = (d[pos + tlen + (i >> 3)] & (1 << (i & 7))) != 0;
      if (marker && b == 0xA1) {
        w.write_sync_a1();
      } else if (marker && b == 0xC2) {
        w.write_sync_c2();
      } else {
        w.write_byte(b);
      }
    }
    disk.set_track(t / sides, t % sides, w.build()); // interleaved by side within a cylinder
    pos += tlen + clen;
  }
  return disk;
}

bool is_fdi(std::span<const std::uint8_t> d) { return d.size() >= 14 && d[0] == 'F' && d[1] == 'D' && d[2] == 'I'; }

FluxDisk flux_from_fdi(std::span<const std::uint8_t> d) {
  if (!is_fdi(d)) {
    throw DiskFormatError("this is not an FDI file");
  }
  FluxDisk disk;
  disk.write_protected = d[0x03] != 0;
  const int cylinders = le16(d, 0x04);
  const int heads = std::max(1, le16(d, 0x06));
  const int data_area = le16(d, 0x0A);
  const int extra = le16(d, 0x0C);
  std::size_t th = 0x0E + static_cast<std::size_t>(extra);
  for (int i = 0; i < cylinders * heads; ++i) {
    if (th + 7 > d.size()) {
      break;
    }
    const int track_offset = le32(d, th);
    const int count = d[th + 6];
    std::vector<TrackSector> secs;
    std::size_t sd = th + 7;
    for (int s = 0; s < count; ++s) {
      if (sd + 7 > d.size()) {
        break;
      }
      TrackSector ts;
      ts.c = d[sd];
      ts.h = d[sd + 1];
      ts.r = d[sd + 2];
      ts.n = d[sd + 3];
      const std::uint8_t flags = d[sd + 4];
      const int sec_offset = le16(d, sd + 5);
      sd += 7;
      ts.data = take(d, static_cast<std::int64_t>(data_area) + track_offset + sec_offset,
                     static_cast<std::size_t>(ts.size_bytes()));
      ts.deleted = (flags & 0x80) != 0;
      ts.data_crc_error = (flags & 0x3F) == 0; // no CRC-valid size bit: the sector had a CRC error
      secs.push_back(std::move(ts));
    }
    disk.set_track(i / heads, i % heads, mfm_format::build_standard_track(secs));
    th = sd;
  }
  return disk;
}

bool is_known_disk_image(std::span<const std::uint8_t> d) {
  return d.size() >= 8 && (is_ipf(d) || is_ct_raw(d) || is_hfe(d) || is_hfe_v3(d) || is_hxc_mfm(d) || is_scp(d) || is_mfi(d) || is_udi(d) ||
                           is_fdi(d) || is_cpc_dsk(d) || is_td0(d) || is_copyqm(d) || is_anadisk(d) || is_imd(d) || is_d88(d) || is_flux_stream_set(d) ||
                           is_scl(d) || is_trd(d) || is_sorcerer_disk(d) || is_pc98_fdi(d, d.size()) || is_nfd(d));
}

std::shared_ptr<const MfmTrack> build_fitting_track(const std::vector<TrackSector>& sectors, bool fm,
                                                    bool high_density) {
  if (sectors.empty()) {
    return fm ? fm_format::build_standard_track(sectors) : mfm_format::build_standard_track(sectors);
  }
  int used = 0;
  for (const auto& s : sectors) {
    used += (s.data_size_override > 0 ? s.data_size_override : s.size_bytes()) + (fm ? 33 : 62);
  }
  const int count = static_cast<int>(sectors.size());
  if (fm) { // a revolution's bytes, less what comes before the first sector
    // (an 8-inch track's gaps are longer: 58 bytes between sectors of 512)
    return fm_format::build_standard_track(
        sectors, std::clamp(((high_density ? 5208 : 3125) - 16 - used) / count, 1, high_density ? 58 : 21));
  }
  return mfm_format::build_standard_track(sectors,
                                          std::clamp(((high_density ? 10416 : 6250) - 146 - used) / count, 1, 78));
}

namespace {

FluxDisk read_disk_image(std::span<const std::uint8_t> d, const DiskGeometry* raw_fallback) {
  if (d.size() < 8) {
    throw DiskFormatError("the disk image is empty or too small");
  }
  if (is_ipf(d)) {
    return flux_from_ipf(d);
  }
  if (is_pc98_fdi(d, d.size()) || is_nfd(d)) {
    return read_pc98_disk(d, "").disk;
  }
  if (is_ct_raw(d)) {
    return flux_from_ct_raw(d);
  }
  if (is_hfe(d) || is_hfe_v3(d)) {
    return flux_from_hfe(d);
  }
  if (is_hxc_mfm(d)) {
    return flux_from_hxc_mfm(d);
  }
  if (is_scp(d)) {
    return flux_from_scp(d);
  }
  if (is_mfi(d)) {
    return flux_from_mfi(d);
  }
  if (is_udi(d)) {
    return flux_from_udi(d);
  }
  if (is_fdi(d)) {
    return flux_from_fdi(d);
  }
  if (is_cpc_dsk(d)) {
    return flux_from_cpc_dsk(d);
  }
  if (is_d88(d)) {
    return flux_from_d88(d);
  }
  if (is_td0(d)) {
    return flux_from_td0(d);
  }
  if (is_copyqm(d)) {
    return flux_from_copyqm(d);
  }
  if (is_anadisk(d)) {
    return flux_from_anadisk(d);
  }
  if (is_imd(d)) {
    return flux_from_imd(d);
  }
  if (is_flux_stream_set(d)) {
    return flux_from_stream_set(d);
  }
  if (is_kryoflux_stream(d) || is_hxc_stream(d)) {
    throw DiskFormatError("this is one track of a flux stream dump: open the whole set (a zip of its track files)");
  }
  if (is_scl(d)) {
    return flux_from_scl(d);
  }
  if (is_trd(d)) {
    return flux_from_trd(d);
  }
  if (is_sorcerer_disk(d)) {
    return flux_from_sorcerer_disk(d);
  }
  if (d.size() == 40u * 16u * 256u) {
    return flux_from_raw_sectors(d, DiskGeometry::fd5());
  }
  return flux_from_raw_sectors(d, raw_fallback != nullptr ? *raw_fallback : DiskGeometry::plus3());
}

} // namespace

FluxDisk load_disk_image(std::span<const std::uint8_t> d, const DiskGeometry* raw_fallback) {
  FluxDisk disk = read_disk_image(d, raw_fallback);
  if (is_flux_image(d)) {
    collapse_duplicate_flux_tracks(disk);
  }
  disk.captured = is_flux_image(d);
  return disk;
}

} // namespace vitrine::devices

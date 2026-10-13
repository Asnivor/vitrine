// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/analysis/disk_info.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <map>
#include <span>

namespace vitrine::devices {

namespace {

// A sector's bytes by its ID on one track, or null.
const DecodedSector* find(const std::vector<DecodedSector>& t, int r) {
  for (const auto& s : t) {
    if (s.r == r && s.has_data) {
      return &s;
    }
  }
  return nullptr;
}

int le16(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 1 < d.size() ? d[at] | (d[at + 1] << 8) : 0;
}

std::string printable(std::span<const std::uint8_t> bytes) {
  std::string s;
  for (const auto b : bytes) {
    const char c = static_cast<char>(b & 0x7F);
    s.push_back(c >= 32 && c < 127 ? c : '?');
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  return s;
}

// ---- +3DOS (the PCW/+3 CP/M format, and the CPC's DATA and SYSTEM formats) ----

struct CpmFormat {
  const char* name;
  int first_id;        // the sector ids on each track: first_id .. first_id + 8
  int reserved_tracks; // before the directory
  int dir_entries;
  int block_size;      // bytes
  int blocks;          // on the disk (for free space)
};

// The +3's own format (also the PCW's): 1 reserved track, 64 entries, 1K blocks, 175 blocks.
constexpr CpmFormat kPlus3{"+3DOS", 1, 1, 64, 1024, 175};
// The CPC's DATA format (ids &C1-&C9, no reserved tracks) and SYSTEM format (&41-&49, two).
constexpr CpmFormat kCpcData{"+3DOS (CPC data format)", 0xC1, 0, 64, 1024, 180};
constexpr CpmFormat kCpcSystem{"+3DOS (CPC system format)", 0x41, 2, 64, 1024, 171};

struct CpmDisk {
  const FluxDisk& disk;
  const CpmFormat& f;
  std::map<int, std::vector<DecodedSector>> cache;

  const std::vector<DecodedSector>& track(int c) {
    auto it = cache.find(c);
    if (it == cache.end()) {
      std::vector<DecodedSector> t;
      if (const auto tr = disk.track(c, 0)) {
        WeakBitRng rng(0);
        t = mfm_format::decode_sectors(*tr, rng);
      }
      it = cache.emplace(c, std::move(t)).first;
    }
    return it->second;
  }
  // The data area's logical 512-byte sector `n` (counted from the directory's first sector).
  const DecodedSector* logical(int n) {
    return find(track(f.reserved_tracks + n / 9), f.first_id + n % 9);
  }
  std::vector<std::uint8_t> block(int b) {
    std::vector<std::uint8_t> out;
    const int per = f.block_size / 512;
    for (int i = 0; i < per; ++i) {
      const auto* s = logical(b * per + i);
      if (s == nullptr) {
        return {};
      }
      out.insert(out.end(), s->data.begin(), s->data.end());
    }
    return out;
  }
};

bool read_cpm(const FluxDisk& disk, const CpmFormat& f, DiskReport& out) {
  CpmDisk d{disk, f, {}};
  // The directory: the data area's first blocks (64 entries of 32 bytes = 2K).
  std::vector<std::uint8_t> dir;
  for (int i = 0; i < f.dir_entries * 32 / 512; ++i) {
    const auto* s = d.logical(i);
    if (s == nullptr || s->n != 2 || s->data.size() != 512 || !s->data_crc_ok || s->deleted) {
      return false;  // not a CP/M directory where one would be
    }
    dir.insert(dir.end(), s->data.begin(), s->data.begin() + 512);
  }
  struct File {
    int user = 0;
    std::string name;
    bool read_only = false, system = false;
    std::map<int, std::pair<int, std::vector<int>>> extents;  // extent number -> records, blocks
  };
  std::map<std::string, File> files;
  int used_blocks = 0;
  bool any = false;
  for (std::size_t e = 0; e + 32 <= dir.size(); e += 32) {
    const auto* x = dir.data() + e;
    if (x[0] == 0xE5 || x[0] > 15) {
      continue;  // free (or a label / timestamp entry)
    }
    // a plausible name: printable 7-bit characters
    bool ok = true;
    for (int i = 1; i <= 11; ++i) {
      const int c = x[i] & 0x7F;
      ok = ok && c >= 32 && c < 127;
    }
    if (!ok) {
      return false;
    }
    any = true;
    std::string name = printable({x + 1, 8});
    const std::string ext = printable({x + 9, 3});
    if (!ext.empty()) {
      name += "." + ext;
    }
    if (name.empty()) {
      name = "(no name)";  // all spaces: a trick some loaders use to keep a file out of sight
    }
    auto& file = files[std::to_string(x[0]) + ":" + name];
    file.user = x[0];
    file.name = name;
    file.read_only = (x[9] & 0x80) != 0;
    file.system = (x[10] & 0x80) != 0;
    const int extent = (x[12] & 0x1F) | (x[14] << 5);
    std::vector<int> blocks;
    for (int i = 16; i < 32; ++i) {
      if (x[i] != 0) {
        blocks.push_back(x[i]);
      }
    }
    used_blocks += static_cast<int>(blocks.size());
    file.extents[extent] = {x[15], std::move(blocks)};
  }
  if (!any && dir.empty()) {
    return false;
  }
  out.filesystem = f.name;
  for (auto& [key, file] : files) {
    CatalogueEntry entry;
    entry.name = file.name;
    entry.user = file.user;
    entry.read_only = file.read_only;
    entry.system = file.system;
    std::vector<int> blocks;
    int size = 0;
    for (const auto& [n, ext] : file.extents) {
      size = n * 16384 + ext.first * 128;
      blocks.insert(blocks.end(), ext.second.begin(), ext.second.end());
    }
    entry.size = size;
    // the +3DOS header: "PLUS3DOS" and the file's own header in the first 128 bytes
    if (!blocks.empty()) {
      const auto first = d.block(blocks.front());
      if (first.size() >= 128 && std::string(first.begin(), first.begin() + 8) == "PLUS3DOS") {
        const std::span<const std::uint8_t> h(first);
        const int type = h[15];
        entry.length = le16(h, 16);
        const int p1 = le16(h, 18);
        switch (type) {
        case 0:
          entry.kind = "BASIC";
          if (p1 < 32768) {
            entry.autostart = p1;
          }
          break;
        case 1: entry.kind = "Number array"; break;
        case 2: entry.kind = "Character array"; break;
        case 3:
          entry.kind = "CODE";
          entry.address = p1;
          break;
        default: break;
        }
      }
    }
    out.files.push_back(std::move(entry));
  }
  out.free_bytes = std::max(f.blocks - f.dir_entries * 32 / f.block_size - used_blocks, 0) * f.block_size;
  return true;
}

// ---- TR-DOS (the Pentagon's Beta Disk) ----

bool read_trdos(const FluxDisk& disk, DiskReport& out) {
  const auto t0 = disk.track(0, 0);
  if (!t0) {
    return false;
  }
  WeakBitRng rng(0);
  const auto sectors = mfm_format::decode_sectors(*t0, rng);
  const auto* info = find(sectors, 9);  // the disk's own information sector
  if (info == nullptr || info->data.size() < 256 || info->data[0xE7] != 0x10) {
    return false;  // TR-DOS marks its disks with &10 at &E7
  }
  out.filesystem = "TR-DOS";
  out.label = printable({info->data.data() + 0xF5, 8});
  out.free_bytes = le16(info->data, 0xE5) * 256;
  for (int r = 1; r <= 8; ++r) {
    const auto* s = find(sectors, r);
    if (s == nullptr) {
      break;
    }
    for (std::size_t e = 0; e + 16 <= s->data.size(); e += 16) {
      const auto* x = s->data.data() + e;
      if (x[0] == 0) {
        return true;  // the end of the catalogue
      }
      if (x[0] == 1) {
        continue;  // deleted
      }
      CatalogueEntry entry;
      entry.name = printable({x, 8}) + "<" + static_cast<char>(x[8]) + ">";
      entry.size = x[13] * 256;
      entry.length = x[11] | (x[12] << 8);
      if (x[8] == 'B') {
        entry.kind = "BASIC";
      } else if (x[8] == 'C') {
        entry.kind = "CODE";
        entry.address = x[9] | (x[10] << 8);
      }
      out.files.push_back(std::move(entry));
    }
  }
  return true;
}

} // namespace

bool unusual(const DiskReport& report, const TrackReport& t) {
  if (!t.present || static_cast<int>(t.sectors.size()) != report.usual_sectors) {
    return true;
  }
  return std::ranges::any_of(t.sectors, [&](const SectorReport& s) {
    return s.n != report.usual_n || s.data_bytes != (128 << (s.n & 7)) || s.deleted || !s.id_crc_ok ||
           !s.data_crc_ok || !s.has_data || s.weak;
  });
}

DiskReport analyse_disk(const FluxDisk& disk) {
  DiskReport out;
  out.cylinders = disk.cylinders();
  out.sides = disk.sides();
  for (int c = 0; c < disk.cylinders(); ++c) {
    for (int h = 0; h < std::max(disk.sides(), 1); ++h) {
      TrackReport t;
      t.cylinder = c;
      t.side = h;
      if (const auto tr = disk.track(c, h)) {
        t.present = true;
        // read twice with different weak-bit draws: a sector that comes back different is weak
        WeakBitRng a(1);
        WeakBitRng b(2);
        const auto one = mfm_format::decode_sectors(*tr, a);
        const auto two = mfm_format::decode_sectors(*tr, b);
        for (std::size_t i = 0; i < one.size(); ++i) {
          const auto& s = one[i];
          SectorReport r{s.c, s.h, s.r, s.n, static_cast<int>(s.data.size()), s.deleted, s.id_crc_ok,
                         s.data_crc_ok, s.has_data, i < two.size() && two[i].data != s.data};
          t.sectors.push_back(r);
        }
      }
      out.tracks.push_back(std::move(t));
    }
  }
  // the usual layout: the commonest (sector count, size) among the tracks
  std::map<std::pair<int, int>, int> layouts;
  for (const auto& t : out.tracks) {
    if (t.present && !t.sectors.empty()) {
      ++layouts[{static_cast<int>(t.sectors.size()), t.sectors.front().n}];
    }
  }
  int best = 0;
  for (const auto& [layout, count] : layouts) {
    if (count > best) {
      best = count;
      out.usual_sectors = layout.first;
      out.usual_n = layout.second;
    }
  }
  // the boot sector: track 0's sector 1, 512 bytes adding up to 3
  if (const auto t0 = disk.track(0, 0)) {
    WeakBitRng rng(0);
    const auto sectors = mfm_format::decode_sectors(*t0, rng);
    if (const auto* s = find(sectors, 1); s != nullptr && s->data.size() == 512) {
      unsigned sum = 0;
      for (const auto b : s->data) {
        sum += b;
      }
      out.boot_sector = (sum & 0xFF) == 3;
    }
  }
  out.protection = detect_disk_protection(disk);
  if (!read_trdos(disk, out)) {
    for (const auto* f : {&kPlus3, &kCpcData, &kCpcSystem}) {
      DiskReport attempt;
      if (read_cpm(disk, *f, attempt)) {
        out.filesystem = attempt.filesystem;
        out.files = std::move(attempt.files);
        out.free_bytes = attempt.free_bytes;
        break;
      }
    }
  }
  return out;
}

} // namespace vitrine::devices

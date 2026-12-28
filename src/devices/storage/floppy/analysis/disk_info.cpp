// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The FSMZ, MZ CP/M and MRS format readers below follow michalhucik's mzdisk:
// Derived from: mzdisk @ a11696a0ed src/libs/mzdsk_ipldisk/*, src/libs/mzdsk_cpm/*, src/libs/mzdsk_mrs/* (GPL-3.0)
//   Copyright (C) 2015-2026 Michal Hucik, https://github.com/michalhucik/mzdisk

#include "devices/storage/floppy/analysis/disk_info.h"

#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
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

// ---- the BBC Micro: Acorn DFS (FM) and ADFS (MFM) ----

// A track's sectors in whichever density they are recorded: MFM, else FM.
std::vector<DecodedSector> any_density(const MfmTrack& t, WeakBitRng& rng) {
  auto s = mfm_format::decode_sectors(t, rng);
  if (s.empty()) {
    s = fm_format::decode_sectors(t, rng);
  }
  return s;
}

// DFS: track 0's sectors 0 and 1 hold the catalogue (the Advanced User Guide): the title's 12 characters
// split between them, the entries' names and directories in sector 0 (8 bytes each from 8), their load,
// exec, length and start sector in sector 1 (8 bytes each from 8, the top bits packed in byte 6 of each),
// the number of entries x 8 at sector 1's byte 5, the boot option in byte 6 bits 4-5, the sector count in
// byte 6 bits 0-1 and byte 7. A double-sided disc's other side is another catalogue (drive 2).
bool read_dfs_side(const FluxDisk& disk, int side, DiskReport& out) {
  const auto t0 = disk.track(0, side);
  if (!t0) {
    return false;
  }
  WeakBitRng rng(0);
  const auto sectors = fm_format::decode_sectors(*t0, rng);
  const auto* s0 = find(sectors, 0);
  const auto* s1 = find(sectors, 1);
  if (s0 == nullptr || s1 == nullptr || s0->data.size() < 256 || s1->data.size() < 256) {
    return false;
  }
  const auto& a = s0->data;
  const auto& b = s1->data;
  const int count = b[5];
  const int total = ((b[6] & 3) << 8) | b[7];
  if ((count & 7) != 0 || count > 248 || total < 2 || total > 800) {
    return false;
  }
  if (side == 0) {
    out.filesystem = "Acorn DFS";
    // the title: 8 characters in sector 0, 4 in sector 1, ended by a zero or padded with spaces
    out.label.clear();
    for (int i = 0; i < 12; ++i) {
      const auto c = static_cast<char>(i < 8 ? a[static_cast<std::size_t>(i)] : b[static_cast<std::size_t>(i - 8)]);
      if (c == 0) {
        break;
      }
      out.label.push_back(c >= 32 && c < 127 ? c : '?');
    }
    while (!out.label.empty() && out.label.back() == ' ') {
      out.label.pop_back();
    }
  }
  int used = 2;
  for (int e = 8; e <= count; e += 8) {
    const std::uint8_t* n = a.data() + e;
    const std::uint8_t* m = b.data() + e;
    CatalogueEntry entry;
    std::string name;
    for (int i = 0; i < 7; ++i) {
      const char c = static_cast<char>(n[i] & 0x7F);
      if (c != ' ' && c != 0) {
        name.push_back(c);
      }
    }
    const char dir = static_cast<char>(n[7] & 0x7F);
    entry.name = (side == 0 ? std::string() : std::string(":2.")) + dir + "." + name;
    entry.read_only = (n[7] & 0x80) != 0;
    const int extra = m[6];
    entry.length = m[4] | (m[5] << 8) | (((extra >> 4) & 3) << 16);
    entry.size = (entry.length + 255) / 256 * 256;
    // load and exec as *INFO shows them: 18 bits, the top two set meaning the I/O processor (&FFxxxx);
    // a program whose exec is BASIC's entry (&8023) is BASIC
    const int load = m[0] | (m[1] << 8) | (((extra >> 2) & 3) << 16);
    const int exec = m[2] | (m[3] << 8) | (((extra >> 6) & 3) << 16);
    const auto info = [](int v) {
      char buf[12];
      std::snprintf(buf, sizeof buf, (v >> 16) == 3 ? "FF%04X" : "%06X", static_cast<unsigned>(v & ((v >> 16) == 3 ? 0xFFFF : 0x3FFFF)));
      return std::string(buf);
    };
    entry.kind = (exec & 0xFFFF) == 0x8023 ? "BASIC" : "load " + info(load) + " exec " + info(exec);
    used += entry.size / 256;
    out.files.push_back(std::move(entry));
  }
  if (side == 0) {
    out.free_bytes = std::max(total - used, 0) * 256;
  }
  return true;
}

bool read_dfs(const FluxDisk& disk, DiskReport& out) {
  if (!read_dfs_side(disk, 0, out)) {
    return false;
  }
  if (disk.sides() > 1) {
    read_dfs_side(disk, 1, out);
  }
  return true;
}

// ADFS (the old map, S, M and L): the free space map in logical sectors 0 and 1, the root directory in
// 2-6 ("Hugo" after its first byte), 47 entries of 26 bytes from byte 5: the name (10, the attributes
// in its top bits), load, exec and length (4 each), the start sector (3).
bool read_adfs(const FluxDisk& disk, DiskReport& out) {
  const auto t0 = disk.track(0, 0);
  if (!t0) {
    return false;
  }
  WeakBitRng rng(0);
  const auto sectors = mfm_format::decode_sectors(*t0, rng);
  std::vector<std::uint8_t> dir;
  for (int r = 2; r <= 6; ++r) {
    const auto* s = find(sectors, r);
    if (s == nullptr || s->data.size() < 256) {
      return false;
    }
    dir.insert(dir.end(), s->data.begin(), s->data.end());
  }
  if (dir[1] != 'H' || dir[2] != 'u' || dir[3] != 'g' || dir[4] != 'o') {
    return false;
  }
  out.filesystem = "Acorn ADFS";
  for (int e = 0; e < 47; ++e) {
    const std::uint8_t* x = dir.data() + 5 + e * 26;
    if (x[0] == 0) {
      break;
    }
    CatalogueEntry entry;
    for (int i = 0; i < 10; ++i) {
      const char c = static_cast<char>(x[i] & 0x7F);
      if (c == 0 || c == 0x0D) {
        break;
      }
      entry.name.push_back(c);
    }
    const bool directory = (x[3] & 0x80) != 0;
    entry.read_only = (x[2] & 0x80) == 0 && (x[1] & 0x80) != 0;
    entry.length = x[18] | (x[19] << 8) | (x[20] << 16) | (x[21] << 24);
    entry.size = (entry.length + 255) / 256 * 256;
    entry.kind = directory ? "directory" : "";
    if (!directory) {
      entry.address = x[10] | (x[11] << 8) | (x[12] << 16) | (x[13] << 24);
    }
    out.files.push_back(std::move(entry));
  }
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

// ---- the MGT format's directory: SAMDOS and MasterDOS (the SAM Coupé), G+DOS (the +D and DISCiPLE) ----

// 80 tracks a side, 10 sectors of 512; the directory is tracks 0-3 of side 0, two 256-byte entries to a
// sector. An entry: the type (0 erased; bit 7 hidden, bit 6 protected on the SAM), the name (10), the
// sectors used (big-endian), the first track (bit 7 the side) and sector, the sector map; G+DOS keeps a
// Spectrum tape header at 211-219, SAMDOS the file's page, offset, length (236-241) and its start
// line or execution address (242-244). See the SAM Coupé Technical Manual, "SAMDOS directory".
// UNI-DOS (S.D. Software's DOS for the +D and DISCiPLE, 1990) keeps G+DOS's entries, with bit 7 hidden and bit 6
// protected, as the SAM's, and type 12 a subdirectory (its disk's "CONVERSION/" paths).
constexpr int kMgtDataSectors = (80 * 2 - 4) * 10;

bool mgt_layout(const FluxDisk& disk) {
  const auto t0 = disk.track(0, 0);
  if (!t0) {
    return false;
  }
  WeakBitRng rng(0);
  const auto sectors = mfm_format::decode_sectors(*t0, rng);
  for (int r = 1; r <= 10; ++r) {
    const auto* s = find(sectors, r);
    if (s == nullptr || s->data.size() != 512) {
      return false;
    }
  }
  return true;
}

// A type the format knows: G+DOS's Spectrum files 1-11, UNI-DOS's subdirectory 12, the SAM's 16-23.
bool mgt_type(int t) { return (t >= 1 && t <= 12) || (t >= 16 && t <= 23); }

const char* mgt_kind(int t) {
  switch (t) {
  case 1: return "BASIC";
  case 2: return "Number array";
  case 3: return "Character array";
  case 4: return "CODE";
  case 5: return "48K snapshot";
  case 6: return "Microdrive file";
  case 7: return "SCREEN$";
  case 8: return "Special";
  case 9: return "128K snapshot";
  case 10: return "Opentype";
  case 11: return "Execute";
  case 12: return "Directory";
  case 16: return "BASIC";
  case 17: return "Number array";
  case 18: return "Character array";
  case 19: return "CODE";
  case 20: return "SCREEN$";
  case 21: return "Directory";
  case 22: return "Driver";
  case 23: return "Driver bootstrap";
  default: return "";
  }
}

bool read_mgt(const FluxDisk& disk, DiskReport& out) {
  if (!mgt_layout(disk)) {
    return false;
  }
  std::vector<CatalogueEntry> files;
  int valid = 0, invalid = 0, used = 0;
  bool sam = false, unidos = false;
  for (int track = 0; track < 4; ++track) {
    const auto t = disk.track(track, 0);
    if (!t) {
      continue;
    }
    WeakBitRng rng(0);
    const auto sectors = mfm_format::decode_sectors(*t, rng);
    for (int r = 1; r <= 10; ++r) {
      const auto* s = find(sectors, r);
      if (s == nullptr || s->data.size() != 512) {
        continue;
      }
      for (std::size_t half = 0; half < 2; ++half) {
        const auto e = std::span<const std::uint8_t>(s->data).subspan(half * 256, 256);
        if (e[0] == 0) {
          continue;  // erased, or never used
        }
        const int type = e[0] & 0x3F;
        const int count = (e[11] << 8) | e[12];
        const int first_track = e[13] & 0x7F, first_sector = e[14];
        // a printable first letter (a control code later in a name is seen: one disk's DOS is "samdos", &14)
        const bool name_ok = e[1] >= 0x20 && e[1] < 0x7F;
        if (!mgt_type(type) || count < 1 || count > kMgtDataSectors || first_track >= 80 || first_sector < 1 ||
            first_sector > 10 || ((e[13] & 0x80) == 0 && first_track < 4) || !name_ok) {
          ++invalid;
          continue;
        }
        ++valid;
        used += count;
        sam = sam || type >= 16;
        unidos = unidos || type == 12 || (type < 16 && (e[0] & 0xC0) != 0);
        CatalogueEntry f;
        f.name = printable(e.subspan(1, 10));
        f.size = count * 512;
        f.kind = mgt_kind(type);
        f.system = (e[0] & 0x80) != 0;  // (SAMDOS's and UNI-DOS's hidden bit; G+DOS leaves it 0)
        f.read_only = (e[0] & 0x40) != 0;
        if (type >= 16) {
          // SAMDOS: the length in pages and the rest; CODE's address from its page (one past ROM 0's
          // section) and offset; BASIC's start line, if it starts itself
          f.length = e[239] * 16384 + (le16(e, 240) & 0x3FFF);
          if (type == 19) {
            f.address = ((e[236] & 0x1F) + 1) * 16384 + (le16(e, 237) & 0x3FFF);
          } else if (type == 16 && e[242] != 0xFF) {
            f.autostart = le16(e, 243);
          }
        } else {
          // G+DOS: the Spectrum tape header at 211-219 (type, length, start, length of program, line)
          f.length = le16(e, 212);
          if (type == 4) {
            f.address = le16(e, 214);
          } else if (type == 1 && le16(e, 218) < 10000) {
            f.autostart = le16(e, 218);
          } else if (type == 5) {
            f.length = 49152;
          } else if (type == 7) {
            f.length = 6912;
            f.address = 16384;
          }
        }
        files.push_back(std::move(f));
      }
    }
  }
  // a directory that mostly makes sense (a disk of another format has none, or nonsense)
  if (valid == 0 || invalid * 4 > valid) {
    return false;
  }
  out.filesystem = sam ? "SAMDOS" : unidos ? "UNI-DOS" : "G+DOS";
  out.files = std::move(files);
  out.free_bytes = std::max(kMgtDataSectors - used, 0) * 510;  // 510 bytes of each sector hold the file
  return true;
}

// ---- CP/M on the Exidy Sorcerer's Micropolis disks ----

// 77 tracks of 16 sectors of 256 bytes (an image the Sorcerer format lays out in FM). The CP/M system takes
// tracks 0-1, the directory track 2 (128 entries of 32 bytes, 2K allocation blocks 0 and 1), and the data
// starts on track 3 (block 2). Blocks are 2K: block b is on track 2 + b/2, sectors 8*(b&1) .. +7. Read from the
// local CP/M disks' directory and BIOS (the BIOS is at &A900 in the loaded system; its directory entries are
// the standard CP/M 2.2 ones).
bool read_sorcerer_cpm(const FluxDisk& disk, DiskReport& out) {
  if (disk.cylinders() != 77 || std::max(disk.sides(), 1) != 1) {
    return false;
  }
  std::map<int, std::vector<DecodedSector>> cache;
  const auto track_sectors = [&](int cylinder) -> const std::vector<DecodedSector>& {
    auto it = cache.find(cylinder);
    if (it == cache.end()) {
      std::vector<DecodedSector> t;
      if (const auto tr = disk.track(cylinder, 0)) {
        WeakBitRng rng(0);
        t = fm_format::decode_sectors(*tr, rng);
      }
      it = cache.emplace(cylinder, std::move(t)).first;
    }
    return it->second;
  };
  std::vector<std::uint8_t> dir;
  dir.reserve(128 * 32);
  for (int r = 0; r < 16; ++r) {
    const auto* s = find(track_sectors(2), r);
    if (s == nullptr || !s->has_data || s->data.size() != 256) {
      return false;
    }
    dir.insert(dir.end(), s->data.begin(), s->data.begin() + 256);
  }
  struct File {
    int user = 0;
    std::string name;
    bool read_only = false, system = false;
    std::map<int, std::pair<int, int>> extents;  // extent number -> record count, block count
  };
  std::map<std::string, File> files;
  int used_blocks = 0;
  bool any = false;
  for (std::size_t e = 0; e + 32 <= dir.size(); e += 32) {
    const auto* x = dir.data() + e;
    if (x[0] == 0xE5) {
      continue;  // free
    }
    if (x[0] > 15) {
      return false;  // not a CP/M directory
    }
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
      name = "(no name)";
    }
    auto& file = files[std::to_string(x[0]) + ":" + name];
    file.user = x[0];
    file.name = name;
    file.read_only = (x[9] & 0x80) != 0;
    file.system = (x[10] & 0x80) != 0;
    const int extent = (x[12] & 0x1F) | ((x[14] & 0x3F) << 5);
    int blocks = 0;
    for (int i = 16; i < 32; ++i) {
      if (x[i] != 0) {
        ++blocks;
      }
    }
    used_blocks += blocks;
    file.extents[extent] = {x[15], blocks};
  }
  if (!any) {
    return false;
  }
  out.filesystem = "CP/M";
  for (auto& [key, file] : files) {
    CatalogueEntry entry;
    entry.name = file.name;
    entry.user = file.user;
    entry.read_only = file.read_only;
    entry.system = file.system;
    int size = 0;
    for (const auto& [extent, records] : file.extents) {
      size = extent * 16384 + records.first * 128;
    }
    entry.size = size;
    out.files.push_back(std::move(entry));
  }
  out.free_bytes = std::max(150 - 2 - used_blocks, 0) * 2048;
  return true;
}

// ---- MDOS (the Didaktik 40/80) ----

// 512-byte sectors numbered from 1, the boot sector first. Its &B1 bit 4 says two sides, &B2 the cylinders and &B3
// the sectors a track (as Fuse's disk.c reads them). The directory is the disk's logical sectors 6-13 (counted
// cylinder by cylinder, the sides together): 128 entries of 32 bytes, &E5 free. An entry is a Spectrum tape
// header (the type letter, P a program, B bytes, N and C arrays, S a snapshot the interface's button saved; the name,
// 10; the length; two parameters, the bytes' address first) and its first logical sector at 17-18. A length 0 entry is a label: Ultrasoft's disks
// show "Zadaj RUN!" in their catalogues that way. Read from the TOSEC disks' own directories.
bool read_mdos(const FluxDisk& disk, DiskReport& out) {
  const auto t0 = disk.track(0, 0);
  if (!t0) {
    return false;
  }
  WeakBitRng rng(0);
  const auto first = mfm_format::decode_sectors(*t0, rng);
  const auto* boot = find(first, 1);
  if (boot == nullptr || boot->data.size() != 512) {
    return false;
  }
  const int sides = (boot->data[0xB1] & 0x10) != 0 ? 2 : 1;
  const int cylinders = boot->data[0xB2];
  const int per_track = boot->data[0xB3];
  if (cylinders < 1 || cylinders > 86 || per_track < 8 || per_track > 18 || sides > std::max(disk.sides(), 1)) {
    return false;
  }
  std::vector<CatalogueEntry> files;
  int valid = 0, invalid = 0;
  for (int logical = 6; logical < 14; ++logical) {
    const int cylinder = logical / (per_track * sides);
    const int side = (logical / per_track) % sides;
    const auto t = disk.track(cylinder, side);
    if (!t) {
      return false;
    }
    WeakBitRng r(0);
    const auto sectors = mfm_format::decode_sectors(*t, r);
    const auto* sec = find(sectors, logical % per_track + 1);
    if (sec == nullptr || sec->data.size() != 512) {
      return false;
    }
    for (std::size_t at = 0; at < 512; at += 32) {
      const auto e = std::span<const std::uint8_t>(sec->data).subspan(at, 32);
      if (e[0] == 0xE5 || e[0] == 0) {
        continue;
      }
      const char type = static_cast<char>(e[0]);
      if ((type != 'P' && type != 'B' && type != 'N' && type != 'C' && type != 'S') || e[1] < 0x20 || e[1] >= 0x7F) {
        ++invalid;
        continue;
      }
      ++valid;
      CatalogueEntry f;
      std::string name;
      for (int i = 1; i <= 10 && e[i] != 0; ++i) {
        name.push_back(e[i] >= 0x20 && e[i] < 0x7F ? static_cast<char>(e[i]) : '?');
      }
      f.name = name;
      f.length = le16(e, 11);
      f.size = (f.length + 511) / 512 * 512;
      f.kind = type == 'P'   ? "BASIC"
               : type == 'B' ? "CODE"
               : type == 'N' ? "Number array"
               : type == 'C' ? "Character array"
                             : "Snapshot";
      if (type == 'B' && f.length > 0) {
        f.address = le16(e, 13);
      }
      if (f.length == 0) {
        f.kind.clear();  // a label
      }
      files.push_back(std::move(f));
    }
  }
  if (valid == 0 || invalid * 4 > valid) {
    return false;
  }
  out.filesystem = "MDOS";
  out.files = std::move(files);
  return true;
}

// ---- Sord FD-5 DOS ----
// 40 tracks, one side, sixteen 256-byte sectors numbered 1-16: 640 blocks, block = track * 16 + (R - 1). Block 0
// (with a copy in block 7) is the 128-byte volume descriptor; its geometry table at offset 0x1C is the one the
// FD-5 ROM copies from its own &1705 (40 tracks, 1 side, 16 sectors, 68 directory entries, data from block 30).
// Blocks 8-12 hold the allocation map (640 16-bit words: &FFFF free, &FFFD end of a file's chain, &FFFE system),
// blocks 13-29 the directory (68 entries of 64 bytes) and blocks 30-639 the data. An entry's first 43 bytes are
// the M5-side file header (byte 0 type, bytes 1-9 name, bytes 10-13 load address and length, bytes 14-15 entry
// point for a machine-code file); its FD-5 part has the first data block at 0x2F, the EOF block at 0x35 and the
// EOF offset in that block at 0x3B, so the size is EOF block * 256 + offset.
struct Fd5Disk {
  const FluxDisk& disk;
  std::map<int, std::vector<DecodedSector>> cache;

  const DecodedSector* sector(int block) {
    if (block < 0 || block >= 40 * 16) {
      return nullptr;
    }
    const int cylinder = block / 16;
    auto it = cache.find(cylinder);
    if (it == cache.end()) {
      std::vector<DecodedSector> t;
      if (const auto tr = disk.track(cylinder, 0)) {
        WeakBitRng rng(0);
        t = mfm_format::decode_sectors(*tr, rng);
      }
      it = cache.emplace(cylinder, std::move(t)).first;
    }
    const auto* s = find(it->second, block % 16 + 1);
    if (s == nullptr || s->n != 1 || s->data.size() != 256 || !s->data_crc_ok || s->deleted) {
      return nullptr;
    }
    return s;
  }
  std::vector<std::uint8_t> block(int n) {
    const auto* s = sector(n);
    return s != nullptr ? s->data : std::vector<std::uint8_t>{};
  }
};

bool read_fd5dos(const FluxDisk& disk, DiskReport& out) {
  Fd5Disk d{disk, {}};
  const auto volume = d.block(0);
  if (volume.size() != 256) {
    return false;
  }
  const auto* g = volume.data() + 0x1C;
  if (g[0] != 40 || g[3] != 1 || g[5] != 16 || g[7] != 128 || g[8] != 2 || g[0x19] != 30) {
    return false;  // not the FD-5's volume descriptor
  }
  std::vector<std::uint8_t> dir;
  for (int b = 13; b <= 29; ++b) {
    const auto block = d.block(b);
    if (block.empty()) {
      return false;
    }
    dir.insert(dir.end(), block.begin(), block.end());
  }
  std::vector<CatalogueEntry> files;
  for (std::size_t at = 0; at + 64 <= dir.size(); at += 64) {
    const auto* e = dir.data() + at;
    if (e[0] == 0) {
      continue;  // free entry
    }
    std::string name;
    for (int i = 2; i <= 10; ++i) {
      if (e[i] == 0) {
        break;
      }
      name.push_back(e[i] >= 0x20 && e[i] < 0x7F ? static_cast<char>(e[i]) : '?');
    }
    while (!name.empty() && name.back() == ' ') {
      name.pop_back();
    }
    CatalogueEntry f;
    f.name = name.empty() ? "(no name)" : name;
    f.size = (e[0x35] | (e[0x36] << 8)) * 256 + e[0x3B];
    const std::uint8_t type = e[1];
    if (type == 0x80) {
      f.kind = "BASIC";
    } else if (type == 0x00 || type == 0x02) {
      f.kind = "CODE";
      f.address = e[0x0B] | (e[0x0C] << 8);
      f.length = e[0x0D] | (e[0x0E] << 8);
    }
    files.push_back(std::move(f));
  }
  int free_blocks = -1;
  std::vector<std::uint8_t> map;
  bool map_ok = true;
  for (int b = 8; b <= 12; ++b) {
    const auto block = d.block(b);
    if (block.empty()) {
      map_ok = false;
      break;
    }
    map.insert(map.end(), block.begin(), block.end());
  }
  if (map_ok) {
    free_blocks = 0;
    for (std::size_t i = 0; i + 1 < map.size(); i += 2) {
      if ((map[i] | (map[i + 1] << 8)) == 0xFFFF) {
        ++free_blocks;
      }
    }
  }
  out.filesystem = "FD-5 DOS";
  out.files = std::move(files);
  out.free_bytes = free_blocks < 0 ? -1 : free_blocks * 256;
  return true;
}

// ---- Sharp MRS (Vlastimil Vesely's TRIPS FAT file system; mzdisk's FSMRS) ----
//
// The same MZ CP/M geometry (16 x 256-byte boot track, 9 x 512-byte data tracks), laid out as
// 512-byte blocks numbered from track 0; the FAT starts at block 36 (marker &FA) and the directory
// follows it (&FD). The FAT and directory are stored inverted. mzdisk's fsmrs_init detects the
// original layout's third FAT sector, which is marked &FD rather than &FA.
bool read_mz_mrs(const FluxDisk& disk, DiskReport& out) {
  std::map<int, std::vector<DecodedSector>> cache;
  auto decoded_track = [&](int cylinder, int side) -> const std::vector<DecodedSector>& {
    const int key = (cylinder << 1) | side;
    auto it = cache.find(key);
    if (it == cache.end()) {
      std::vector<DecodedSector> sectors;
      if (const auto track = disk.track(cylinder, side)) {
        WeakBitRng rng(0);
        sectors = mfm_format::decode_sectors(*track, rng);
      }
      it = cache.emplace(key, std::move(sectors)).first;
    }
    return it->second;
  };
  const auto& boot_track = decoded_track(0, 1);
  if (boot_track.size() != 16 || boot_track.front().data.size() != 256) {
    return false;
  }
  const auto& first_track = decoded_track(0, 0);
  if (first_track.size() != 9 || first_track.front().data.size() != 512) {
    return false;
  }
  const auto read_block = [&](int block, std::vector<std::uint8_t>& dst) -> bool {
    const int abstrack = block / 9;
    const int sector = block % 9 + 1;
    for (const auto& s : decoded_track(abstrack / 2, abstrack % 2)) {
      if (s.r == sector && s.has_data && s.data.size() == 512) {
        dst = s.data;
        for (auto& b : dst) {
          b = static_cast<std::uint8_t>(~b);
        }
        return true;
      }
    }
    return false;
  };
  constexpr int kFatBlock = 36;
  constexpr int kBlocks = 1440;
  std::vector<std::uint8_t> fat;
  if (!read_block(kFatBlock, fat) || fat.size() != 512 || fat[kFatBlock] != 0xFA) {
    return false;
  }
  int pos = kFatBlock;
  while (pos < 512 && fat[static_cast<std::size_t>(pos)] == 0xFA) {
    ++pos;
  }
  int fat_sectors = pos - kFatBlock;
  int dir_block = pos;
  while (pos < 512 && fat[static_cast<std::size_t>(pos)] == 0xFD) {
    ++pos;
  }
  int dir_sectors = pos - dir_block;
  if (fat_sectors == 0 || dir_sectors == 0) {
    return false;
  }
  if (fat_sectors == 2 && dir_block == kFatBlock + 2 && dir_sectors >= 2) {
    // The original layout's third FAT sector is marked as a directory block.
    fat_sectors = 3;
    dir_block = kFatBlock + 3;
    --dir_sectors;
  }
  if (fat_sectors > 3 || dir_sectors > 8) {
    return false;
  }
  fat.resize(static_cast<std::size_t>(fat_sectors) * 512);
  for (int s = 1; s < fat_sectors; ++s) {
    std::vector<std::uint8_t> block;
    if (!read_block(kFatBlock + s, block)) {
      return false;
    }
    std::copy(block.begin(), block.end(), fat.begin() + s * 512);
  }
  int free_blocks = 0;
  for (int i = 0; i < kBlocks; ++i) {
    const std::uint8_t value = i < static_cast<int>(fat.size()) ? fat[static_cast<std::size_t>(i)] : 0;
    if (value != 0xFF && value == 0) {
      ++free_blocks;
    }
  }
  std::vector<std::uint8_t> dir;
  for (int s = 0; s < dir_sectors; ++s) {
    std::vector<std::uint8_t> block;
    if (!read_block(dir_block + s, block)) {
      return false;
    }
    dir.insert(dir.end(), block.begin(), block.end());
  }
  out.filesystem = "MRS";
  out.free_bytes = free_blocks * 512;
  for (std::size_t i = 0; i + 32 <= dir.size(); i += 32) {
    const auto* e = dir.data() + i;
    if (e[0] <= 0x20 || e[11] == 0) {
      continue;
    }
    const int blocks = e[14] | (e[15] << 8);
    if (blocks > kBlocks) {
      continue;
    }
    std::string name;
    for (int k = 0; k < 8; ++k) {
      name.push_back(e[k] >= 32 && e[k] < 127 ? static_cast<char>(e[k]) : '?');
    }
    while (!name.empty() && name.back() == ' ') {
      name.pop_back();
    }
    std::string ext;
    for (int k = 0; k < 3; ++k) {
      ext.push_back(e[8 + k] >= 32 && e[8 + k] < 127 ? static_cast<char>(e[8 + k]) : '?');
    }
    while (!ext.empty() && ext.back() == ' ') {
      ext.pop_back();
    }
    if (!ext.empty()) {
      name += "." + ext;
    }
    if (name.empty()) {
      name = "(no name)";
    }
    CatalogueEntry entry;
    entry.name = std::move(name);
    entry.size = blocks * 512;
    out.files.push_back(std::move(entry));
  }
  return true;
}

// ---- Sharp MZ CP/M 2.x (mzdisk's DPB presets: SD 9x512 / 2K blocks, HD 18x512 / 4K blocks) ----
//
// The DSK's logical track 1 is the 16 x 256-byte boot track; the CP/M data area starts four
// logical tracks in (abstrack 4 = cylinder 2, side 0), nine or eighteen 512-byte sectors a track.
// A DPB block maps to a physical sector by 128-byte records, as mzdisk's mzdsk_cpm_block_to_physical.
bool read_mz_cpm(const FluxDisk& disk, DiskReport& out) {
  std::map<int, std::vector<DecodedSector>> cache;
  auto decoded_track = [&](int cylinder, int side) -> const std::vector<DecodedSector>& {
    const int key = (cylinder << 1) | side;
    auto it = cache.find(key);
    if (it == cache.end()) {
      std::vector<DecodedSector> sectors;
      if (const auto track = disk.track(cylinder, side)) {
        WeakBitRng rng(0);
        sectors = mfm_format::decode_sectors(*track, rng);
      }
      it = cache.emplace(key, std::move(sectors)).first;
    }
    return it->second;
  };
  const auto& boot_track = decoded_track(0, 1);
  if (boot_track.size() != 16 || boot_track.front().data.size() != 256) {
    return false;
  }
  const auto& first_track = decoded_track(0, 0);
  if (first_track.empty() || first_track.front().data.size() != 512) {
    return false;
  }
  const bool hd = first_track.size() == 18;
  if (!hd && first_track.size() != 9) {
    return false;
  }
  const int spt = hd ? 72 : 36;       // logical 128-byte records a track
  const int block_size = hd ? 4096 : 2048;
  const int phys_sectors = hd ? 18 : 9;
  constexpr int kOff = 4;             // reserved logical tracks
  constexpr int kDsm = 350;
  constexpr int kDirEntries = 128;
  const auto read_sector = [&](int abstrack, int sector) -> const DecodedSector* {
    const auto& sectors = decoded_track(abstrack / 2, abstrack % 2);
    for (const auto& s : sectors) {
      if (s.r == sector && s.has_data && s.data.size() == 512) {
        return &s;
      }
    }
    return nullptr;
  };
  const auto read_block = [&](int block, std::vector<std::uint8_t>& dst) -> bool {
    const int logical_sector = (block * block_size) / 128;
    int abstrack = logical_sector / spt + kOff;
    int sector = (logical_sector % spt) / 4 + 1;
    int offset = (logical_sector % 4) * 128;
    dst.clear();
    while (static_cast<int>(dst.size()) < block_size) {
      const auto* s = read_sector(abstrack, sector);
      if (s == nullptr) {
        return false;
      }
      dst.insert(dst.end(), s->data.begin() + offset, s->data.end());
      offset = 0;
      if (++sector > phys_sectors) {
        sector = 1;
        ++abstrack;
      }
    }
    dst.resize(static_cast<std::size_t>(block_size));
    return true;
  };
  // The directory is the first two allocation blocks (AL0 = &C0, AL1 = 0).
  std::vector<std::uint8_t> dir;
  for (int block = 0; block < 2; ++block) {
    std::vector<std::uint8_t> data;
    if (!read_block(block, data)) {
      return false;
    }
    dir.insert(dir.end(), data.begin(), data.end());
  }
  struct File {
    int user = 0;
    std::string name;
    bool read_only = false, system = false;
    int size = 0;
  };
  std::vector<File> files;
  std::vector<bool> used(static_cast<std::size_t>(kDsm + 1), false);
  used[0] = true; // the directory's two blocks
  used[1] = true;
  bool any = false;
  for (int i = 0; i < kDirEntries; ++i) {
    const auto* e = dir.data() + i * 32;
    if (e[0] == 0xE5 || e[0] > 15) {
      continue;
    }
    any = true;
    std::string name;
    for (int k = 0; k < 8; ++k) {
      const char c = static_cast<char>(e[1 + k] & 0x7F);
      name.push_back(c >= 32 && c < 127 ? c : '?');
    }
    while (!name.empty() && name.back() == ' ') {
      name.pop_back();
    }
    std::string ext;
    for (int k = 0; k < 3; ++k) {
      const char c = static_cast<char>(e[9 + k] & 0x7F);
      ext.push_back(c >= 32 && c < 127 ? c : '?');
    }
    while (!ext.empty() && ext.back() == ' ') {
      ext.pop_back();
    }
    if (!ext.empty()) {
      name += "." + ext;
    }
    if (name.empty()) {
      name = "(no name)";
    }
    const int extent = (e[14] << 5) | e[12];
    const int size = (extent * 128 + e[15]) * 128;
    const bool read_only = (e[9] & 0x80) != 0;
    const bool system = (e[10] & 0x80) != 0;
    auto found = std::find_if(files.begin(), files.end(), [&](const File& f) {
      return f.user == e[0] && f.name == name;
    });
    if (found == files.end()) {
      files.push_back(File{e[0], name, read_only, system, size});
    } else {
      found->size = std::max(found->size, size);
    }
    for (int k = 0; k < 16; k += 2) {
      const int block = e[16 + k] | (e[17 + k] << 8); // 16-bit block numbers (DSM > 255)
      if (block > 0 && block <= kDsm) {
        used[static_cast<std::size_t>(block)] = true;
      }
    }
  }
  if (!any) {
    return false;
  }
  out.filesystem = hd ? "MZ CP/M (HD)" : "MZ CP/M (SD)";
  int free_blocks = 0;
  for (int block = 0; block <= kDsm; ++block) {
    if (!used[static_cast<std::size_t>(block)]) {
      ++free_blocks;
    }
  }
  out.free_bytes = free_blocks * block_size;
  for (auto& file : files) {
    CatalogueEntry entry;
    entry.name = file.name;
    entry.user = file.user;
    entry.size = file.size;
    entry.read_only = file.read_only;
    entry.system = file.system;
    out.files.push_back(std::move(entry));
  }
  return true;
}

// ---- Sharp FSMZ (the MZ-700/MZ-800 Disk BASIC format; mzdisk's FSMZ) ----
//
// 256-byte blocks, 16 to a cylinder: block 0 is the IPLPRO header, block 15 the DINFO block and
// blocks 16-23 the directory (8 x 32-byte entries, the first reserved). A block's logical track is
// block >> 4; the interface's head 0 is the DSK header's side 1, and the disk's bytes are stored
// inverted (the MB8876's inverted data bus restores them). See mzdisk's mzdsk_ipldisk.h/c.
bool read_fsmz(const FluxDisk& disk, DiskReport& out) {
  std::map<int, std::vector<DecodedSector>> cache;
  auto decoded_track = [&](int cylinder, int side) -> const std::vector<DecodedSector>& {
    const int key = (cylinder << 1) | side;
    auto it = cache.find(key);
    if (it == cache.end()) {
      std::vector<DecodedSector> sectors;
      if (const auto track = disk.track(cylinder, side)) {
        WeakBitRng rng(0);
        sectors = mfm_format::decode_sectors(*track, rng);
      }
      it = cache.emplace(key, std::move(sectors)).first;
    }
    return it->second;
  };
  auto read_block = [&](int block, std::vector<std::uint8_t>& dst) -> bool {
    const int logical_track = block >> 4;
    const int cylinder = logical_track >> 1;
    const int side = (logical_track & 1) ^ 1;
    const auto& sectors = decoded_track(cylinder, side);
    const auto* s = find(sectors, (block & 15) + 1);
    if (s == nullptr || !s->has_data || s->deleted || s->data.size() != 256) {
      return false;
    }
    dst.resize(256);
    for (std::size_t i = 0; i < 256; ++i) {
      dst[i] = static_cast<std::uint8_t>(~s->data[i]);
    }
    return true;
  };
  std::vector<std::uint8_t> boot;
  if (!read_block(0, boot) || boot[0] != 0x03 || std::memcmp(boot.data() + 1, "IPLPRO", 6) != 0) {
    return false;
  }
  std::vector<std::uint8_t> dinfo;
  int free_blocks = 0;
  if (read_block(15, dinfo)) {
    const int total = dinfo[4] | (dinfo[5] << 8);
    const int used = dinfo[2] | (dinfo[3] << 8);
    free_blocks = std::max(total + 1 - used, 0);
  }
  out.filesystem = "FSMZ";
  out.free_bytes = free_blocks * 256;
  for (int position = 1; position < 64; ++position) {
    std::vector<std::uint8_t> block;
    if (!read_block(16 + position / 8, block)) {
      break;
    }
    const auto* e = block.data() + (position & 7) * 32;
    if (e[0] == 0) {
      continue; // deleted or unused
    }
    CatalogueEntry entry;
    for (int i = 0; i < 17; ++i) {
      const int c = e[1 + i] & 0x7F;
      if (c == 0 || c == 0x0D) {
        break;
      }
      entry.name.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : '?');
    }
    while (!entry.name.empty() && entry.name.back() == ' ') {
      entry.name.pop_back();
    }
    if (entry.name.empty()) {
      entry.name = "(no name)";
    }
    entry.size = e[20] | (e[21] << 8);
    entry.read_only = e[18] != 0;
    switch (e[0]) {
    case 1: entry.kind = "machine code"; break;
    case 2: entry.kind = "bootstrap"; entry.system = true; break;
    case 3: entry.kind = "BASIC data"; break;
    case 5: entry.kind = "BASIC"; break;
    default: break;
    }
    out.files.push_back(std::move(entry));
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
        const auto one = any_density(*tr, a);
        const auto two = any_density(*tr, b);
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
  if (!read_trdos(disk, out) && !read_mgt(disk, out) && !read_dfs(disk, out) && !read_adfs(disk, out) &&
      !read_mdos(disk, out) && !read_sorcerer_cpm(disk, out) && !read_mz_mrs(disk, out) && !read_mz_cpm(disk, out) &&
      !read_fsmz(disk, out) &&
      !read_fd5dos(disk, out)) {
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

emu::DiskInfo::Report disk_info_report(const DiskReport& r, std::string name) {
  emu::DiskInfo::Report out;
  out.name = std::move(name);
  out.cylinders = r.cylinders;
  out.sides = r.sides;
  out.layout = std::to_string(r.usual_sectors) + " sectors of " + std::to_string(128 << (r.usual_n & 7)) + " bytes";
  out.protection = r.protection == DiskProtection::None ? "" : std::string(disk_protection_name(r.protection));
  out.filesystem = r.filesystem;
  out.boot_sector = r.boot_sector;
  out.label = r.label;
  out.free_bytes = r.free_bytes;
  for (const auto& f : r.files) {
    std::string detail = f.kind;
    if (f.autostart) {
      detail += " LINE " + std::to_string(*f.autostart);
    }
    if (f.address) {
      detail += " " + std::to_string(*f.address) + "," + std::to_string(f.length);
    }
    out.files.push_back({f.name, f.size, detail, f.system});
  }
  for (const auto& t : r.tracks) {
    emu::DiskInfo::Track track{t.cylinder, t.side, t.present, unusual(r, t), {}};
    for (const auto& sec : t.sectors) {
      track.sectors.push_back({sec.c, sec.h, sec.r, sec.n, sec.data_bytes, sec.deleted, !sec.id_crc_ok,
                               !sec.data_crc_ok, !sec.has_data, sec.weak});
    }
    out.tracks.push_back(std::move(track));
  }
  return out;
}

} // namespace vitrine::devices

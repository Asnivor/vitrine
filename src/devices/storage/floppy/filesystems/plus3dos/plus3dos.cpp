// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/filesystems/plus3dos/plus3dos.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <stdexcept>

namespace vitrine::devices::plus3dos {

namespace {

constexpr int kTracks = 40;
constexpr int kSectors = 9;
constexpr int kSectorBytes = 512;
constexpr int kBlockBytes = 1024;
constexpr int kDirBlocks = 2;  // 64 entries of 32 bytes
constexpr int kBlocks = (kTracks - 1) * kSectors * kSectorBytes / kBlockBytes;  // 175, after the reserved track

// The disk specification in track 0's first sector: +3 format, single-sided, 40 tracks, 9 sectors of
// 512 bytes, 1 reserved track, 1K blocks, 2 directory blocks, the read/write and format gaps.
constexpr std::array<std::uint8_t, 10> kSpec{0x00, 0x00, 40, 9, 2, 1, 3, 2, 0x2A, 0x52};

void put_name(std::uint8_t* at, const std::string& name) {
  const auto dot = name.find('.');
  const auto base = name.substr(0, dot);
  const auto ext = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (int i = 0; i < 8; ++i) {
    at[i] = static_cast<std::uint8_t>(i < static_cast<int>(base.size()) ? base[static_cast<std::size_t>(i)] : ' ');
  }
  for (int i = 0; i < 3; ++i) {
    at[8 + i] = static_cast<std::uint8_t>(i < static_cast<int>(ext.size()) ? ext[static_cast<std::size_t>(i)] : ' ');
  }
}

// The sectors' order round the track: an interleave of 3, so that +3DOS, reading a sector at a time,
// finds the next one coming up rather than just gone - a file loads in about half the time.
constexpr std::array<int, 9> kOrder{1, 4, 7, 2, 5, 8, 3, 6, 9};

// The extended .dsk image of 9 x 512 (ids 1-9) a track, from the disk's sectors: track t, side h
// is sectors[(t * heads + h) * 9 ...].
std::vector<std::uint8_t> to_edsk(const std::vector<std::array<std::uint8_t, kSectorBytes>>& sectors, const Geometry& g) {
  std::vector<std::uint8_t> out(256, 0);
  const char* sig = "EXTENDED CPC DSK File\r\nDisk-Info\r\n";
  std::memcpy(out.data(), sig, std::strlen(sig));
  const char* creator = "Vitrine       ";
  std::memcpy(out.data() + 0x22, creator, 14);
  out[0x30] = static_cast<std::uint8_t>(g.cylinders);
  out[0x31] = static_cast<std::uint8_t>(g.heads);
  constexpr int kTrackBytes = 256 + kSectors * kSectorBytes;
  const int tracks = g.cylinders * g.heads;
  for (int t = 0; t < tracks; ++t) {
    out[static_cast<std::size_t>(0x34 + t)] = static_cast<std::uint8_t>(kTrackBytes >> 8);
  }
  for (int t = 0; t < tracks; ++t) {
    std::vector<std::uint8_t> info(256, 0);
    std::memcpy(info.data(), "Track-Info\r\n", 12);
    const int cylinder = t / g.heads;
    const int head = t % g.heads;
    info[0x10] = static_cast<std::uint8_t>(cylinder);
    info[0x11] = static_cast<std::uint8_t>(head);
    info[0x14] = 2;  // 512-byte sectors
    info[0x15] = kSectors;
    info[0x16] = 0x4E;  // gap 3
    info[0x17] = 0xE5;  // filler
    for (int s = 0; s < kSectors; ++s) {
      auto* e = info.data() + 0x18 + s * 8;
      e[0] = static_cast<std::uint8_t>(cylinder);
      e[1] = static_cast<std::uint8_t>(head);
      e[2] = static_cast<std::uint8_t>(kOrder[static_cast<std::size_t>(s)]);
      e[3] = 2;
      e[6] = kSectorBytes & 0xFF;
      e[7] = kSectorBytes >> 8;
    }
    out.insert(out.end(), info.begin(), info.end());
    for (int s = 0; s < kSectors; ++s) {
      const auto& d = sectors[static_cast<std::size_t>(t * kSectors + kOrder[static_cast<std::size_t>(s)] - 1)];
      out.insert(out.end(), d.begin(), d.end());
    }
  }
  return out;
}

} // namespace

std::vector<std::uint8_t> header(FileType type, std::size_t data_length, std::uint16_t param1, std::uint16_t param2) {
  std::vector<std::uint8_t> h(128, 0);
  std::memcpy(h.data(), "PLUS3DOS", 8);
  h[8] = 0x1A;  // soft end of file
  h[9] = 1;     // issue
  h[10] = 0;    // version
  const auto total = static_cast<std::uint32_t>(data_length + 128);
  for (int i = 0; i < 4; ++i) {
    h[static_cast<std::size_t>(11 + i)] = static_cast<std::uint8_t>(total >> (8 * i));
  }
  // +3 BASIC's own header, as a tape's: type, length, parameter 1, parameter 2
  h[15] = static_cast<std::uint8_t>(type);
  h[16] = static_cast<std::uint8_t>(data_length & 0xFF);
  h[17] = static_cast<std::uint8_t>((data_length >> 8) & 0xFF);
  h[18] = static_cast<std::uint8_t>(param1 & 0xFF);
  h[19] = static_cast<std::uint8_t>(param1 >> 8);
  h[20] = static_cast<std::uint8_t>(param2 & 0xFF);
  h[21] = static_cast<std::uint8_t>(param2 >> 8);
  unsigned sum = 0;
  for (int i = 0; i < 127; ++i) {
    sum += h[static_cast<std::size_t>(i)];
  }
  h[127] = static_cast<std::uint8_t>(sum & 0xFF);
  return h;
}

std::string directory_name(std::string_view tape_name, std::set<std::string>& used) {
  std::string base;
  for (const char c : tape_name) {
    const auto u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (std::isalnum(static_cast<unsigned char>(u)) != 0 || u == '-' || u == '_' || u == '$' || u == '!') {
      base.push_back(u);
    }
    if (base.size() == 8) {
      break;
    }
  }
  if (base.empty()) {
    base = "FILE";
  }
  std::string name = base;
  for (int n = 1; used.contains(name); ++n) {
    const auto suffix = std::to_string(n);
    name = base.substr(0, 8 - suffix.size()) + suffix;
  }
  used.insert(name);
  return name;
}

std::vector<std::uint8_t> make_disk(const std::vector<File>& files) {
  std::vector<Placement> placements;
  return make_disk(files, placements);
}

std::vector<std::uint8_t> make_disk(const std::vector<File>& files, std::vector<Placement>& placements) {
  return make_disk(files, placements, Geometry{}, {});
}

std::vector<std::uint8_t> make_disk(const std::vector<File>& files, std::vector<Placement>& placements,
                                    const Geometry& geometry, const std::vector<RawArea>& raw) {
  if (geometry.cylinders < kTracks || geometry.heads < 1 || geometry.heads > 2 || geometry.cylinders > 85) {
    throw std::invalid_argument("not a +3 disk geometry");
  }
  placements.clear();
  const int heads = geometry.heads;
  std::vector<std::array<std::uint8_t, kSectorBytes>> sectors(static_cast<std::size_t>(geometry.cylinders * heads * kSectors));
  for (auto& s : sectors) {
    s.fill(0xE5);  // as FORMAT leaves them
  }
  const auto at = [&](int cylinder, int head, int s) -> std::array<std::uint8_t, kSectorBytes>& {
    return sectors[static_cast<std::size_t>((cylinder * heads + head) * kSectors + s)];
  };
  // track 0, sector 1: the disk specification, the rest of track 0 blank
  for (int s = 0; s < kSectors; ++s) {
    at(0, 0, s).fill(0);
  }
  std::copy(kSpec.begin(), kSpec.end(), at(0, 0, 0).begin());

  // the data area: logical 512-byte sectors from track 1 of side 0; block b is logical sectors 2b
  // and 2b+1
  const auto logical = [&](int n) -> std::array<std::uint8_t, kSectorBytes>& {
    return at(1 + n / kSectors, 0, n % kSectors);
  };
  std::vector<std::uint8_t> directory(kDirBlocks * kBlockBytes, 0xE5);
  std::set<std::string> names;
  int next_block = kDirBlocks;
  int entry = 0;
  for (const auto& f : files) {
    std::string name = f.name;
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    if (!names.insert(name).second) {
      throw std::runtime_error("two files called " + name);
    }
    auto bytes = f.header ? header(f.type, f.data.size(), f.param1, f.param2) : std::vector<std::uint8_t>{};
    bytes.insert(bytes.end(), f.data.begin(), f.data.end());
    placements.push_back({next_block * 2});
    const int blocks = static_cast<int>((bytes.size() + kBlockBytes - 1) / kBlockBytes);
    if (next_block + blocks > kBlocks) {
      throw std::runtime_error("the files don't fit on one +3 disk (" + std::to_string(kCapacity / 1024) + "K)");
    }
    // the file's blocks, then a directory entry for each 16K of it
    for (int b = 0; b < blocks; ++b) {
      for (int half = 0; half < 2; ++half) {
        auto& sector = logical((next_block + b) * 2 + half);
        sector.fill(0x1A);  // CP/M's end-of-file filler past the last byte
        const std::size_t from = static_cast<std::size_t>(b * kBlockBytes + half * kSectorBytes);
        if (from < bytes.size()) {
          std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(from), std::min<std::size_t>(kSectorBytes, bytes.size() - from),
                      sector.begin());
        }
      }
    }
    const int records = static_cast<int>((bytes.size() + 127) / 128);
    for (int extent = 0; extent * 16 < blocks; ++extent) {
      if (entry == 64) {
        throw std::runtime_error("too many files for one +3 disk's directory");
      }
      auto* e = directory.data() + entry * 32;
      std::fill(e, e + 32, 0);
      e[0] = 0;  // user 0
      put_name(e + 1, name);
      e[12] = static_cast<std::uint8_t>(extent & 0x1F);
      e[14] = static_cast<std::uint8_t>(extent >> 5);
      e[15] = static_cast<std::uint8_t>(std::min(records - extent * 128, 128));
      for (int i = 0; i < 16 && extent * 16 + i < blocks; ++i) {
        e[16 + i] = static_cast<std::uint8_t>(next_block + extent * 16 + i);
      }
      ++entry;
    }
    next_block += blocks;
  }
  for (int i = 0; i < kDirBlocks * 2; ++i) {
    std::copy_n(directory.begin() + i * kSectorBytes, kSectorBytes, logical(i).begin());
  }
  for (const auto& area : raw) {
    const int count = static_cast<int>((area.data.size() + kSectorBytes - 1) / kSectorBytes);
    for (int i = 0; i < count; ++i) {
      const int cylinder = area.first_cylinder + i / kSectors;
      if (area.head < 0 || area.head >= heads || cylinder >= geometry.cylinders ||
          (area.head == 0 && cylinder < kTracks)) {
        throw std::runtime_error("raw data outside the disk, or over its +3DOS tracks");
      }
      auto& sector = at(cylinder, area.head, i % kSectors);
      sector.fill(0);
      const std::size_t from = static_cast<std::size_t>(i) * kSectorBytes;
      std::copy_n(area.data.begin() + static_cast<std::ptrdiff_t>(from),
                  std::min<std::size_t>(kSectorBytes, area.data.size() - from), sector.begin());
    }
  }
  return to_edsk(sectors, geometry);
}

} // namespace vitrine::devices::plus3dos

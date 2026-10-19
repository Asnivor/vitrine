// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1541's disk layout as "Inside Commodore DOS" describes it: 17 to 21 sectors a track by zone, the BAM at 18/0
// (four bytes a track: the free count and a bitmap, a set bit free), the directory's chain of 18/1 onward with eight
// 32-byte entries a sector, and files as chains of 254-byte blocks.

#include "cores/c64/program_disk.h"

#include "devices/storage/floppy/media/gcr_disk.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace vitrine::cores::c64 {

namespace {

std::size_t sector_index(int track, int sector) {
  std::size_t n = 0;
  for (int t = 1; t < track; ++t) {
    n += static_cast<std::size_t>(devices::gcr_sectors(t));
  }
  return (n + static_cast<std::size_t>(sector)) * 256;
}

} // namespace

std::vector<std::uint8_t> program_disk(std::span<const ProgramFile> files) {
  std::vector<std::uint8_t> d(683 * 256, 0);
  std::vector<std::vector<bool>> used(36);
  for (int t = 1; t <= 35; ++t) {
    used[static_cast<std::size_t>(t)].assign(static_cast<std::size_t>(devices::gcr_sectors(t)), false);
  }
  used[18][0] = true;
  // the blocks a file takes, from track 1 outward
  int track = 1, sector = 0;
  const auto next_free = [&]() -> std::pair<int, int> {
    for (; track <= 35; ++track, sector = 0) {
      if (track == 18) {
        continue;
      }
      for (; sector < devices::gcr_sectors(track); ++sector) {
        if (!used[static_cast<std::size_t>(track)][static_cast<std::size_t>(sector)]) {
          used[static_cast<std::size_t>(track)][static_cast<std::size_t>(sector)] = true;
          return {track, sector};
        }
      }
    }
    throw std::runtime_error("the program files don't fit on a 1541 disk");
  };
  // the directory sectors: 18/1, 18/2...
  int dir_sector = 1;
  used[18][1] = true;
  std::uint8_t* dir = d.data() + sector_index(18, 1);
  dir[1] = 0xFF;
  int entry = 0;
  for (const auto& f : files) {
    if (entry == 8) {
      // the directory's next sector
      const int next = dir_sector + 1;
      used[18][static_cast<std::size_t>(next)] = true;
      dir[0] = 18;
      dir[1] = static_cast<std::uint8_t>(next);
      dir_sector = next;
      dir = d.data() + sector_index(18, next);
      dir[1] = 0xFF;
      entry = 0;
    }
    // the file: its load address, then its bytes
    std::vector<std::uint8_t> body = {static_cast<std::uint8_t>(f.load), static_cast<std::uint8_t>(f.load >> 8)};
    body.insert(body.end(), f.data.begin(), f.data.end());
    const std::size_t blocks = (body.size() + 253) / 254;
    auto [t, s] = next_free();
    const int first_t = t, first_s = s;
    for (std::size_t b = 0; b < blocks; ++b) {
      auto* blk = d.data() + sector_index(t, s);
      const std::size_t from = b * 254;
      const std::size_t n = std::min<std::size_t>(254, body.size() - from);
      std::memcpy(blk + 2, body.data() + from, n);
      if (b + 1 < blocks) {
        const auto [nt, ns] = next_free();
        blk[0] = static_cast<std::uint8_t>(nt);
        blk[1] = static_cast<std::uint8_t>(ns);
        t = nt;
        s = ns;
      } else {
        blk[0] = 0;
        blk[1] = static_cast<std::uint8_t>(n + 1);  // the last byte used
      }
    }
    auto* e = dir + entry * 32;
    e[2] = 0x82;  // PRG, closed
    e[3] = static_cast<std::uint8_t>(first_t);
    e[4] = static_cast<std::uint8_t>(first_s);
    std::memset(e + 5, 0xA0, 16);
    std::memcpy(e + 5, f.name.data(), std::min<std::size_t>(16, f.name.size()));
    e[0x1E] = static_cast<std::uint8_t>(blocks);
    e[0x1F] = static_cast<std::uint8_t>(blocks >> 8);
    ++entry;
  }
  // the BAM
  auto* bam = d.data() + sector_index(18, 0);
  bam[0] = 18;
  bam[1] = 1;
  bam[2] = 0x41;
  for (int t = 1; t <= 35; ++t) {
    auto* e = bam + 4 * t;
    std::uint32_t bits = 0;
    int free = 0;
    for (int s = 0; s < devices::gcr_sectors(t); ++s) {
      if (!used[static_cast<std::size_t>(t)][static_cast<std::size_t>(s)]) {
        bits |= 1u << s;
        ++free;
      }
    }
    e[0] = static_cast<std::uint8_t>(free);
    e[1] = static_cast<std::uint8_t>(bits);
    e[2] = static_cast<std::uint8_t>(bits >> 8);
    e[3] = static_cast<std::uint8_t>(bits >> 16);
  }
  std::memset(bam + 0x90, 0xA0, 0x1B);
  std::memcpy(bam + 0x90, "VITRINE", 7);
  bam[0xA2] = 'V';
  bam[0xA3] = 'T';
  bam[0xA5] = '2';
  bam[0xA6] = 'A';
  return d;
}

} // namespace vitrine::cores::c64

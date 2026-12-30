// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// NIB and NBZ (formats/nib): LZ77 streams decode; a track read past a revolution is cut to its length; local
// nibbler dumps read their BAM and directory.

#include "devices/storage/floppy/formats/nib/nib.h"
#include "devices/storage/floppy/media/gcr_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace vitrine;
using namespace vitrine::devices;

TEST_CASE("NIB: LZ77 (the Basic Compression Library's stream) decodes", "[floppy][nib]") {
  // marker $FE: "AB", the marker byte itself, then 5 bytes copied from 2 back
  const std::vector<std::uint8_t> in = {0xFE, 'A', 'B', 0xFE, 0x00, 0xFE, 0x05, 0x02};
  const auto out = lz_decompress(in);
  CHECK(out == std::vector<std::uint8_t>{'A', 'B', 0xFE, 'B', 0xFE, 'B', 0xFE, 'B'});
  // a length or offset over 127 takes two groups
  std::vector<std::uint8_t> long_in = {0x01, 'x', 0x01, 0x81, 0x00, 0x01};
  CHECK(lz_decompress(long_in).size() == 129);
}

TEST_CASE("NIB: a track read past a revolution is cut to its length", "[floppy][nib]") {
  // a 7123-byte "track" of syncs and data, read for 8K from just after a sync
  std::vector<std::uint8_t> track(7123);
  std::uint32_t x = 12345;
  for (std::size_t i = 0; i < track.size(); ++i) {
    x = x * 1103515245u + 12345u;
    track[i] = static_cast<std::uint8_t>((x >> 16) | 0x01);  // never $FF from the generator...
    if (track[i] == 0xFF) {
      track[i] = 0x55;
    }
  }
  for (std::size_t s = 300; s < track.size(); s += 340) {
    std::fill_n(track.begin() + static_cast<std::ptrdiff_t>(s), 5, 0xFF);  // ...syncs every 340 bytes
  }
  std::vector<std::uint8_t> raw(0x2000);
  for (std::size_t i = 0; i < raw.size(); ++i) {
    raw[i] = track[(i + 305) % track.size()];  // (starting after a sync)
  }
  const auto r = find_revolution(raw, 7142);
  CHECK(r.length == 7123);
  CHECK(raw[r.start] == 0xFF);
  CHECK(raw[r.start - 1] != 0xFF);
}

TEST_CASE("NIB: local nibbler dumps read their BAM and directory", "[floppy][nib]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "c64" / "disks" / "nib";
  if (!std::filesystem::exists(dir)) {
    SKIP("the NIB dumps are local only");
  }
  int seen = 0;
  for (const auto& f : std::filesystem::directory_iterator(dir)) {
    if (f.path().extension() != ".nib") {
      continue;
    }
    std::ifstream in(f.path(), std::ios::binary);
    const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    INFO(f.path().filename().string());
    REQUIRE(is_nib(data));
    CHECK_FALSE(is_nbz(data));
    const auto disk = load_nib(data);
    CHECK(disk.tracks[0].bit_count > 6000 * 8);
    // track 18 sector 0, the BAM: the directory's first sector, and the DOS version byte
    const auto d64 = to_d64(disk);
    const std::size_t bam = 357 * 256;  // tracks 1-17: 17 x 21 sectors
    CHECK(d64[bam] == 18);
    CHECK(d64[bam + 2] == 0x41);
    ++seen;
  }
  CHECK(seen > 0);
}

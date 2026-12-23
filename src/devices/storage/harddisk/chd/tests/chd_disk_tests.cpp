// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/harddisk/chd/chd_disk.h"
#include "media/convert/convert.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

void put32(Bytes& d, std::size_t at, std::uint64_t v) {
  for (int i = 0; i < 4; ++i) {
    d.at(at + static_cast<std::size_t>(i)) = static_cast<std::uint8_t>(v >> (24 - 8 * i));
  }
}

// A version 5 CHD whose hunks aren't compressed.
Bytes chd(const Bytes& disk, std::uint32_t hunk = 4096) {
  const std::size_t hunks = (disk.size() + hunk - 1) / hunk;
  const std::string_view geometry = "CYLS:4,HEADS:4,SECS:32,BPS:512";
  Bytes d(hunk * (hunks + 1));
  std::ranges::copy(std::string_view("MComprHD"), d.begin());
  put32(d, 8, 124);
  put32(d, 12, 5);
  put32(d, 36, disk.size());
  put32(d, 44, 124);             // the map
  put32(d, 52, 124 + 4 * hunks); // what it is
  put32(d, 56, hunk);
  put32(d, 60, 512);
  for (std::size_t i = 0; i < hunks; ++i) {
    put32(d, 124 + 4 * i, i + 1);
  }
  const auto meta = 124 + 4 * hunks;
  std::ranges::copy(std::string_view("GDDD"), d.begin() + static_cast<std::ptrdiff_t>(meta));
  put32(d, meta + 4, 0x01000000 | (geometry.size() + 1));
  std::ranges::copy(geometry, d.begin() + static_cast<std::ptrdiff_t>(meta + 16));
  std::ranges::copy(disk, d.begin() + static_cast<std::ptrdiff_t>(hunk));
  return d;
}

} // namespace

TEST_CASE("CHD: a hard disk reads as it was", "[harddisk]") {
  Bytes disk(4 * 4 * 32 * 512);
  for (std::size_t i = 0; i < disk.size(); ++i) {
    disk[i] = static_cast<std::uint8_t>(i * 31 + i / 4096);
  }
  const auto file = chd(disk);
  CHECK(devices::ChdDisk::is_disk(file));
  devices::ChdDisk d(file.size(), [&](std::uint64_t at, std::span<std::uint8_t> out) {
    std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(at), out.size(), out.begin());
    return true;
  });
  REQUIRE(d.size() == disk.size());
  Bytes all(disk.size());
  CHECK(d.read(0, all));
  CHECK(all == disk);
  Bytes some(5000);
  CHECK(d.read(4000, some));
  CHECK(std::ranges::equal(some, std::span(disk).subspan(4000, 5000)));
  CHECK_FALSE(d.read(disk.size() - 100, some));
}

TEST_CASE("Media: a hard disk in a CHD or an RS-IDE file is looked into and comes out plain", "[media][harddisk]") {
  // a PC's partition table with one empty partition, and something in it
  Bytes disk(4 * 1024 * 1024);
  const auto entry = 0x1BE;
  disk[entry + 4] = 6;
  disk[entry + 8] = 32;
  disk[entry + 12] = 0xE0;
  disk[entry + 13] = 1;
  disk[510] = 0x55;
  disk[511] = 0xAA;
  disk[32 * 512 + 700] = 0x5A;
  Bytes rs(0x216);
  std::ranges::copy(std::string_view("RS-IDE\x1A\x11"), rs.begin());
  rs[9] = 0x16;
  rs[10] = 2;
  rs.insert(rs.end(), disk.begin(), disk.end());
  for (const auto& [file, name] : {std::pair<Bytes, const char*>{chd(disk), "a.chd"}, {rs, "a.hdf"}}) {
    INFO(name);
    const auto m = media::open_medium(file, name);
    CHECK(m.problem.empty());
    REQUIRE(m.format() != nullptr);
    CHECK(m.format()->kind == media::Kind::HardDisk);
    REQUIRE(m.volumes.size() == 1);
    CHECK(m.volumes[0].type == "FAT16");
    CHECK(m.volumes[0].source->bytes(700, 1) == Bytes{0x5A});
    const auto* plain = media::find_target("hdf");
    REQUIRE(plain != nullptr);
    const auto out = media::convert(m, *plain);
    CHECK(out.losses.empty());
    CHECK(out.image == disk);
  }
}

TEST_CASE("Media: a CD becomes an ISO, or a cue sheet and its file, with what an ISO leaves out said", "[media]") {
  // one data track of twenty sectors, with ISO 9660's mark, as an ISO
  Bytes iso(20 * 2048);
  std::ranges::copy(std::string_view("\x01"
                                     "CD001\x01"),
                    iso.begin() + 16 * 2048);
  iso[19 * 2048 + 5] = 0x77;
  const auto m = media::open_medium(iso, "a.iso");
  const auto cue = media::convert(m, *media::find_target("cue"));
  CHECK(cue.losses.empty());
  CHECK(cue.image.size() == 20 * 2352);
  CHECK(cue.image[19 * 2352 + 16 + 5] == 0x77);
  CHECK(cue.sheet("a.bin") == "FILE \"a.bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n");
}

} // namespace vitrine

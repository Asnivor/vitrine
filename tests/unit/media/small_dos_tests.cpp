// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

// Disks of the Opus Discovery, the Didaktik and SpartaDOS, built by hand.

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

void put(Bytes& d, std::size_t at, std::initializer_list<unsigned> bytes) {
  for (const auto b : bytes) {
    d.at(at++) = static_cast<std::uint8_t>(b);
  }
}
void put(Bytes& d, std::size_t at, std::string_view text) {
  std::ranges::copy(text, d.begin() + static_cast<std::ptrdiff_t>(at));
}
Bytes numbers(std::size_t n) {
  Bytes out(n);
  for (std::size_t i = 0; i < n; ++i) {
    out[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
  }
  return out;
}
void put(Bytes& d, std::size_t at, const Bytes& bytes) {
  std::ranges::copy(bytes, d.begin() + static_cast<std::ptrdiff_t>(at));
}

} // namespace

TEST_CASE("Media: an Opus Discovery disk lists its files", "[media]") {
  Bytes d(40 * 18 * 256, 0xE5);
  put(d, 256, {0xFF, 0, 0, 0, 6, 0});
  put(d, 262, "TESTDISK  ");
  put(d, 272, {(293 + 7 - 1) & 0xFF, 0, 7, 0, 8, 0}); // CODE 32768,293 with its header, in two blocks
  put(d, 278, "screen    ");
  put(d, 288, {9, 0, 10, 0, 10, 0}); // ten bytes of a program's own, after a gap of one block
  put(d, 294, "notes     ");
  put(d, 304, {0xFF, 0, 0xCF, 2, 0xFF, 0xFF});
  put(d, 310, "TESTDISK  ");
  put(d, 8 * 256, {3, 293 & 0xFF, 293 >> 8, 0, 0x80, 0, 0});
  put(d, 8 * 256 + 7, numbers(293));
  put(d, 11 * 256, "0123456789");
  const auto m = media::open_medium(d, "a.opd");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "Opus Discovery");
  CHECK(files.label() == "TESTDISK");
  CHECK(files.free_bytes() == (719 - 10) * 256);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "screen");
  CHECK(list[0].kind == "CODE 32768,293");
  CHECK(files.read(list[0]).bytes == numbers(293));
  CHECK(list[1].size == 10);
  CHECK(files.read(list[1]).bytes == Bytes{'0', '1', '2', '3', '4', '5', '6', '7', '8', '9'});
}

TEST_CASE("Media: a Watford DFS disc lists the files of both its catalogues", "[media]") {
  Bytes d(400 * 256, 0);
  put(d, 0, "WATFORD ");
  put(d, 8, "FIRST  $");
  put(d, 256 + 5, {8, 1, 0x90}); // one file; 400 sectors
  put(d, 256 + 8, {0, 0x19, 0, 0x19, 5, 0, 0, 4});
  put(d, 512, {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA});
  put(d, 520, "SECOND $");
  put(d, 768 + 5, {8, 1, 0x90});
  put(d, 768 + 8, {0, 0x19, 0, 0x19, 6, 0, 0, 5});
  put(d, 4 * 256, "one..");
  put(d, 5 * 256, "two...");
  const auto m = media::open_medium(d, "a.ssd");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.free_bytes() == (400 - 6) * 256);
  CHECK_FALSE(files.can_change());
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[1].name == "SECOND");
  CHECK(files.read(list[1]).bytes == Bytes{'t', 'w', 'o', '.', '.', '.'});
}

TEST_CASE("Media: a Didaktik disk follows its files' chains", "[media]") {
  Bytes d(80 * 2 * 10 * 512, 0);
  put(d, 0xB0, {0x81, 0x14, 80, 10});
  std::fill(d.begin() + 6 * 512, d.begin() + 14 * 512, std::uint8_t{0xE5});
  const auto link = [&](std::size_t n, unsigned to) {
    const auto at = 512 + n / 341 * 512 + n % 341 / 2 * 3;
    if (n % 341 % 2 == 0) {
      d[at] = static_cast<std::uint8_t>(to);
      d[at + 1] = static_cast<std::uint8_t>((d[at + 1] & 15) | to >> 8 << 4);
    } else {
      d[at + 2] = static_cast<std::uint8_t>(to);
      d[at + 1] = static_cast<std::uint8_t>((d[at + 1] & 0xF0) | to >> 8);
    }
  };
  for (std::size_t n = 0; n < 14; ++n) {
    link(n, 0xDDD);
  }
  // 1,100 bytes in sectors 340, 341 and 20: over the edge of the table's first sector
  link(340, 341);
  link(341, 20);
  link(20, 0xE00 + 1100 - 1024);
  const auto data = numbers(1100);
  put(d, 340 * 512, Bytes(data.begin(), data.begin() + 512));
  put(d, 341 * 512, Bytes(data.begin() + 512, data.begin() + 1024));
  put(d, 20 * 512, Bytes(data.begin() + 1024, data.end()));
  put(d, 6 * 512, "Bpicture\0\0"); // (the literal ends at its first zero; the rest are put below)
  put(d, 6 * 512 + 8, {0, 0, 0, 1100 & 0xFF, 1100 >> 8, 0, 0x40, 0, 0, 340 & 0xFF, 340 >> 8, 0, 0x8E, 0});
  const auto m = media::open_medium(d, "a.d80");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "MDOS (Didaktik)");
  CHECK(files.free_bytes() == (1600 - 14 - 3) * 512);
  auto list = files.list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "picture");
  CHECK(list[0].kind == "CODE 16384,1100");
  CHECK(files.read(list[0]).whole());
  CHECK(files.read(list[0]).bytes == data);
  link(341, 340); // it loops
  const auto broken = media::open_medium(d, "a.d80");
  REQUIRE(broken.volumes[0].files);
  CHECK_FALSE(broken.volumes[0].files->read(list[0]).whole());
}

TEST_CASE("Media: a SpartaDOS disk has folders, dates and files with gaps", "[media]") {
  Bytes d(16 + 720 * 128, 0);
  put(d, 0, {0x96, 0x02, 0x80, 0x16, 0x80, 0});
  const auto sector = [](std::size_t n) { return 16 + (n - 1) * 128; };
  put(d, sector(1), {0, 3, 0, 0x30, 0xE0, 7, 0x4C, 0x80, 0x30, 5, 0, 0xD0, 2, 0xF4, 1, 1, 0, 4, 0});
  put(d, sector(1) + 22, "WORK    ");
  put(d, sector(1) + 30, {40, 128, 0x20});
  // the main folder: map 5, entries in 6
  put(d, sector(5) + 4, {6, 0});
  put(d, sector(6), {0x28, 0, 0, 23 * 4, 0, 0});
  put(d, sector(6) + 6, "MAIN       ");
  put(d, sector(6) + 23, {0x09, 7, 0, 300 & 0xFF, 300 >> 8, 0});
  put(d, sector(6) + 29, "GAPS    DAT");
  put(d, sector(6) + 40, {23, 12, 87, 1, 2, 3});
  put(d, sector(6) + 46, {0x10, 7, 0, 1, 0, 0}); // erased
  put(d, sector(6) + 52, "GONE       ");
  put(d, sector(6) + 69, {0x28, 10, 0, 0, 0, 0});
  put(d, sector(6) + 75, "SUB        ");
  // the file: 128 bytes, a gap of 128 and 44 more
  put(d, sector(7) + 4, {8, 0, 0, 0, 9, 0});
  put(d, sector(8), numbers(128));
  put(d, sector(9), numbers(44));
  // the folder in it, with one empty file
  put(d, sector(10) + 4, {11, 0});
  put(d, sector(11), {0x28, 5, 0, 46, 0, 0});
  put(d, sector(11) + 6, "SUB        ");
  put(d, sector(11) + 23, {0x08, 12, 0, 0, 0, 0});
  put(d, sector(11) + 29, "EMPTY      ");
  const auto m = media::open_medium(d, "a.atr");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "SpartaDOS");
  CHECK(files.label() == "WORK");
  CHECK(files.free_bytes() == 500 * 128);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAPS.DAT");
  CHECK(list[0].attributes == "protected");
  CHECK(list[0].date == "1987-12-23 01:02:03");
  auto want = numbers(128);
  want.resize(256);
  const auto rest = numbers(44);
  want.insert(want.end(), rest.begin(), rest.end());
  CHECK(files.read(list[0]).whole());
  CHECK(files.read(list[0]).bytes == want);
  CHECK(list[1].folder);
  const auto inside = files.list(&list[1]);
  REQUIRE(inside.size() == 1);
  CHECK(inside[0].name == "EMPTY");
  CHECK(files.read(inside[0]).whole());
}

} // namespace vitrine

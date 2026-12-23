// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string_view>

using namespace vitrine;

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes numbers(std::size_t size) {
  Bytes b(size);
  for (std::size_t i = 0; i < size; ++i) {
    b[i] = static_cast<std::uint8_t>(i * 11 + i / 253);
  }
  return b;
}
void put(Bytes& d, std::size_t at, std::string_view text) {
  std::ranges::copy(text, d.begin() + static_cast<std::ptrdiff_t>(at));
}
void le(Bytes& d, std::size_t at, std::uint32_t v, int count) {
  for (int i = 0; i < count; ++i) {
    d[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
  }
}

struct Entry {
  std::string_view name;
  std::uint32_t load, run, size, place;
  bool folder = false;
};
// A folder of `size` bytes: 0x500, whose names carry the attributes, or 0x800.
Bytes folder(std::size_t size, std::string_view mark, const std::vector<Entry>& entries) {
  Bytes d(size);
  d[0] = d[size - 6] = 7;
  put(d, 1, mark);
  put(d, size - 5, mark);
  std::size_t at = 5;
  for (const auto& e : entries) {
    std::fill_n(d.begin() + static_cast<std::ptrdiff_t>(at), 10, std::uint8_t{0x0D});
    put(d, at, e.name);
    le(d, at + 10, e.load, 4);
    le(d, at + 14, e.run, 4);
    le(d, at + 18, e.size, 4);
    le(d, at + 22, e.place, 3);
    if (size == 0x800) {
      d[at + 25] = e.folder ? 0x0B : 0x07;
    } else {
      d[at] |= 0x80;
      d[at + (e.folder ? 3 : 2)] |= 0x80; // a folder; a locked file
    }
    at += 26;
  }
  return d;
}
void old_map(Bytes& d, std::uint32_t sectors, std::uint32_t free_from) {
  le(d, 0, free_from, 3);
  le(d, 0x100, sectors - free_from, 3);
  le(d, 0xFC, sectors, 3);
  d[0x1FE] = 3;
  put(d, 0xF7, "GMS"); // "GAMES", its letters by turns
  put(d, 0x1F6, "AE");
}
Bytes file(const media::Medium& m, std::string_view path) {
  const auto f = media::find_file(*m.volumes.at(0).files, path);
  REQUIRE(f);
  const auto data = m.volumes[0].files->read(*f);
  CHECK(data.whole());
  return data.bytes;
}

} // namespace

TEST_CASE("ADFS: a disk of the old map, with a folder", "[media][adfs]") {
  Bytes d(163840);
  old_map(d, 640, 20);
  const auto program = numbers(700);
  const auto root = folder(0x500, "Hugo", {{"!BOOT", 0, 0xFFFFFFFF, 3, 7}, {"LIB", 0, 0, 0x500, 8, true}});
  const auto lib = folder(0x500, "Hugo", {{"PROG", 0xFFFF1900, 0xFFFF8023, 700, 13}});
  std::ranges::copy(root, d.begin() + 0x200);
  put(d, 7 * 256, "*.\r");
  std::ranges::copy(lib, d.begin() + 8 * 256);
  std::ranges::copy(program, d.begin() + 13 * 256);

  const auto m = media::open_medium(d, "games.adf");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files);
  const auto& files = *m.volumes[0].files;
  CHECK(m.format()->id == "adfs");
  CHECK(files.name() == "ADFS");
  CHECK(files.label() == "GAMES");
  CHECK(files.free_bytes() == 620u * 256);
  const auto top = files.list();
  REQUIRE(top.size() == 2);
  CHECK(top[0].name == "!BOOT");
  CHECK(top[0].attributes == "locked");
  CHECK(top[1].folder);
  CHECK(file(m, "LIB/PROG") == program);
  CHECK(files.list(&top[1]).at(0).kind == "load &FFFF1900, run &FFFF8023");
}

TEST_CASE("ADFS: an L disk's sides, by turns in its image or one after the other", "[media][adfs]") {
  // the folder is on the second side: sector 1300, track 81; and the file goes from the first side to the second
  const auto program = numbers(1024);
  Bytes apart(655360);
  old_map(apart, 2560, 1400);
  const auto root = folder(0x500, "Hugo", {{"LONG", 0, 0, 1024, 1278}, {"THERE", 0, 0, 0x500, 1300, true}});
  std::ranges::copy(root, apart.begin() + 0x200);
  std::ranges::copy(program, apart.begin() + 1278 * 256);
  std::ranges::copy(folder(0x500, "Hugo", {{"SHORT", 0, 0, 5, 1310}}), apart.begin() + 1300 * 256);
  put(apart, 1310 * 256, "hello");
  Bytes turns(apart.size());
  for (std::size_t track = 0; track < 80; ++track) {
    for (std::size_t side = 0; side < 2; ++side) {
      std::copy_n(apart.begin() + static_cast<std::ptrdiff_t>((side * 80 + track) * 4096), 4096,
                  turns.begin() + static_cast<std::ptrdiff_t>((track * 2 + side) * 4096));
    }
  }
  for (const auto& d : {turns, apart}) {
    const auto m = media::open_medium(d, "large.adl");
    REQUIRE(m.volumes.at(0).files);
    CHECK(file(m, "LONG") == program);
    CHECK(file(m, "THERE/SHORT") == Bytes{'h', 'e', 'l', 'l', 'o'});
  }
}

TEST_CASE("ADFS: a disk of the new map, a file in two pieces and two that share one", "[media][adfs]") {
  constexpr std::size_t kUnit = 128;
  Bytes d(819200);
  const auto bit = [&](std::size_t at) { d[at / 8] |= static_cast<std::uint8_t>(1 << at % 8); };
  std::size_t unit = 0;
  // a piece: its number, then a one at its last unit; the map's bits start after its header and the disk's record
  const auto piece = [&](unsigned id, std::size_t units) {
    const auto at = 512 + unit;
    for (unsigned i = 0; i < 15; ++i) {
      if ((id >> i & 1) != 0) {
        bit(at + i);
      }
    }
    bit(at + units - 1);
    const auto start = unit * kUnit;
    unit += units;
    return start;
  };
  le(d, 4, 0x0202050A, 4); // sectors of 1024, 5 a track, 2 heads
  d[8] = 15;               // bits in a fragment's number
  d[9] = 7;                // 128 bytes a unit
  d[13] = 1;               // one zone
  le(d, 14, 1312, 2);
  le(d, 16, 0x203, 4); // the root: in fragment 2, from its third sector
  le(d, 20, 819200, 4);
  put(d, 26, "Archive   ");

  piece(2, 32); // the two maps and the root
  const auto first = piece(5, 16);
  const auto shared = piece(6, 24);
  const auto free = 512 + unit; // the free piece's number is the way to the next: none
  piece(0, 40);
  le(d, 1, 0x8000 | static_cast<std::uint32_t>(free - 8), 2);
  const auto second = piece(5, 24);
  piece(7, 6400 - unit);

  const auto program = numbers(4500);
  std::copy_n(program.begin(), 2048, d.begin() + static_cast<std::ptrdiff_t>(first));
  std::copy(program.begin() + 2048, program.end(), d.begin() + static_cast<std::ptrdiff_t>(second));
  put(d, shared, "one");
  put(d, shared + 1024, "two");
  // 1990-01-01 00:00:00, in hundredths of a second from 1900, as a BASIC program and as a text
  constexpr std::uint64_t kDate = 32872ull * 86400 * 100;
  const auto high = static_cast<std::uint32_t>(kDate >> 32), low = static_cast<std::uint32_t>(kDate);
  const auto root = folder(0x800, "Nick",
                           {{"!RunImage", 0xFFFFFB00 | high, low, 4500, 0x500},
                            {"One", 0xFFFFFF00 | high, low, 3, 0x601},
                            {"Two\xA9", 0xFFF12300 | high, low, 3, 0x602}});
  std::ranges::copy(root, d.begin() + 0x800);

  const auto m = media::open_medium(d, "archive.adf");
  REQUIRE(m.volumes.at(0).files);
  const auto& files = *m.volumes[0].files;
  CHECK(m.format()->id == "adfs");
  CHECK(files.name() == "ADFS (new map)");
  CHECK(files.label() == "Archive");
  CHECK(files.free_bytes() == 40 * kUnit);
  const auto top = files.list();
  REQUIRE(top.size() == 3);
  CHECK(top[0].kind == "BASIC");
  CHECK(top[0].date == "1990-01-01 00:00:00");
  CHECK(top[1].kind == "Text");
  CHECK(top[2].kind == "type 123");
  CHECK(top[2].name == "Two\xC2\xA9");
  CHECK(file(m, "!RunImage") == program);
  CHECK(file(m, "One") == Bytes{'o', 'n', 'e'});
  CHECK(files.read(top[2]).bytes == Bytes{'t', 'w', 'o'});

  // damage: a map that never ends, and one with nothing in it
  auto broken = d;
  std::fill_n(broken.begin() + 64, 960, std::uint8_t{0});
  const auto b = media::open_medium(broken, "archive.adf");
  if (!b.volumes.empty() && b.volumes[0].files) {
    CHECK_FALSE(b.volumes[0].files->read(top[0]).whole());
  }
}

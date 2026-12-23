// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apple/apple_disk.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <string_view>

// The QL's disks and cartridges, the ZX Spectrum's cartridges, the X68000's disks, and an Apple disk read off its
// cells.

using namespace vitrine;

namespace {

using Bytes = std::vector<std::uint8_t>;

void put(Bytes& d, std::size_t at, std::string_view text) {
  std::ranges::copy(text, d.begin() + static_cast<std::ptrdiff_t>(at));
}
void be(Bytes& d, std::size_t at, std::uint32_t v, int count) {
  for (int i = 0; i < count; ++i) {
    d[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * (count - 1 - i)));
  }
}
Bytes numbers(std::size_t size) {
  Bytes b(size);
  for (std::size_t i = 0; i < size; ++i) {
    b[i] = static_cast<std::uint8_t>(i * 13 + i / 255);
  }
  return b;
}
Bytes file(const media::Medium& m, std::string_view path) {
  const auto f = media::find_file(*m.volumes.at(0).files, path);
  REQUIRE(f);
  const auto data = m.volumes[0].files->read(*f);
  CHECK(data.whole());
  return data.bytes;
}
// A QDOS directory's entry, and what its file starts with.
void ql_entry(Bytes& d, std::size_t at, std::string_view name, std::uint32_t size, int type) {
  be(d, at, size + 64, 4);
  d[at + 5] = static_cast<std::uint8_t>(type);
  be(d, at + 6, 1024, 4);
  be(d, at + 14, static_cast<std::uint32_t>(name.size()), 2);
  put(d, at + 16, name);
  be(d, at + 52, 86400, 4);
}

} // namespace

TEST_CASE("QDOS: a floppy with skewed sectors", "[media][qdos]") {
  // three sectors a group; the order of a cylinder's sectors as the QL's own disks have it
  constexpr std::array<std::uint8_t, 18> kOrder{0x00, 0x03, 0x06, 0x80, 0x83, 0x86, 0x01, 0x04, 0x07,
                                                0x81, 0x84, 0x87, 0x02, 0x05, 0x08, 0x82, 0x85, 0x88};
  Bytes logical(737280);
  put(logical, 0, "QL5AMy disk   ");
  be(logical, 20, 1428, 2); // free, good and all sectors
  be(logical, 22, 1440, 2);
  be(logical, 24, 1440, 2);
  be(logical, 26, 9, 2);
  be(logical, 28, 18, 2);
  be(logical, 30, 80, 2);
  be(logical, 32, 3, 2);
  be(logical, 34, 0, 2); // the directory's end: three entries
  be(logical, 36, 192, 2);
  be(logical, 38, 5, 2);
  std::ranges::copy(kOrder, logical.begin() + 40);
  for (std::size_t g = 0; g < 480; ++g) {
    be(logical, 96 + g * 3, 0xFDFFFF, 3);
  }
  const auto map = [&](std::size_t group, unsigned number, unsigned block) {
    be(logical, 96 + group * 3, number << 12 | block, 3);
  };
  const std::size_t kGroup = 1536;
  map(0, 0xF80, 0);
  map(1, 0, 0); // the directory
  map(7, 1, 0); // the first file, in two pieces
  map(5, 1, 1);
  map(6, 2, 0);
  const auto program = numbers(2000);
  Bytes one(64 + program.size());
  ql_entry(one, 0, "BOOT_exe", 2000, 1);
  std::ranges::copy(program, one.begin() + 64);
  ql_entry(logical, kGroup + 64, "BOOT_exe", 2000, 1);
  ql_entry(logical, kGroup + 128, "readme", 5, 0);
  std::copy_n(one.begin(), kGroup, logical.begin() + 7 * kGroup);
  std::copy(one.begin() + kGroup, one.end(), logical.begin() + 5 * kGroup);
  put(logical, 6 * kGroup + 64, "hello");
  Bytes d(logical.size());
  for (std::size_t s = 0; s < 1440; ++s) {
    const auto cylinder = s / 18, o = std::size_t{kOrder[s % 18]};
    const auto there = cylinder * 18 + (o >> 7) * 9 + ((o & 0x7F) + cylinder * 5) % 9;
    std::copy_n(logical.begin() + static_cast<std::ptrdiff_t>(s * 512), 512,
                d.begin() + static_cast<std::ptrdiff_t>(there * 512));
  }
  const auto m = media::open_medium(d, "disk.img");
  REQUIRE(m.volumes.at(0).files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.name() == "QDOS");
  CHECK(files.label() == "My disk");
  CHECK(files.free_bytes() == 475 * kGroup);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "BOOT_exe");
  CHECK(list[0].kind == "program, data space 1024");
  CHECK(list[1].date == "1961-01-02 00:00:00");
  CHECK(file(m, "BOOT_exe") == program);
  CHECK(file(m, "readme") == Bytes{'h', 'e', 'l', 'l', 'o'});
}

TEST_CASE("ZX Microdrive: BASIC and data files on a cartridge", "[media][mdr]") {
  constexpr std::size_t kLength = 543;
  Bytes d(kLength * 20 + 1);
  const auto check = [&](std::size_t from, std::size_t count) {
    unsigned sum = 0;
    for (std::size_t i = 0; i < count; ++i) {
      sum = (sum + d[from + i]) % 255;
    }
    d[from + count] = static_cast<std::uint8_t>(sum);
  };
  const auto record = [&](std::size_t sector, std::string_view name, int number, int flags, const Bytes& data) {
    const auto at = sector * kLength + 15;
    d[at] = static_cast<std::uint8_t>(flags);
    d[at + 1] = static_cast<std::uint8_t>(number);
    d[at + 2] = static_cast<std::uint8_t>(data.size());
    d[at + 3] = static_cast<std::uint8_t>(data.size() >> 8);
    put(d, at + 4, name);
    std::ranges::copy(data, d.begin() + static_cast<std::ptrdiff_t>(at) + 15);
  };
  Bytes program{0, 0x58, 0x02, 0x05, 0x5D, 0x58, 0x02, 0x0A, 0x00}; // BASIC of 600 bytes, line 10
  const auto body = numbers(600);
  program.insert(program.end(), body.begin(), body.end());
  record(9, "run       ", 0, 4, Bytes(program.begin(), program.begin() + 512));
  record(3, "run       ", 1, 6, Bytes(program.begin() + 512, program.end()));
  record(5, "notes     ", 0, 2, {'h', 'i'});
  for (std::size_t s = 0; s < 20; ++s) {
    const auto at = s * kLength;
    d[at] = 1;
    d[at + 1] = static_cast<std::uint8_t>(20 - s);
    put(d, at + 4, "MYTAPE    ");
    check(at, 14);
    check(at + 15, 14);
    check(at + 30, 512);
  }
  const auto m = media::open_medium(d, "tape.mdr");
  REQUIRE(m.volumes.at(0).files);
  const auto& files = *m.volumes[0].files;
  CHECK(files.label() == "MYTAPE");
  CHECK(files.free_bytes() == 17u * 512);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "notes");
  CHECK(list[1].kind == "BASIC, line 10");
  CHECK(file(m, "run") == body);
  CHECK(file(m, "notes") == Bytes{'h', 'i'});
  d[3 * kLength + 30] ^= 1; // a damaged sector
  const auto damaged = media::open_medium(d, "tape.mdr");
  CHECK_FALSE(damaged.volumes[0].files->read(damaged.volumes[0].files->list()[1]).whole());
}

TEST_CASE("Human68k: an X68000 disk's long names and kana", "[media][human68k]") {
  Bytes d(1261568);
  put(d, 0, "\x60\x1cHudson soft 2.00");
  for (const std::size_t fat : {1024, 3072}) {
    put(d, fat, "\xFE\xFF\xFF");
    put(d, fat + 3, "\xFF\xFF\xFF");
  }
  const std::size_t root = 5120;
  put(d, root, "LONGFILETXT");
  d[root + 11] = 0x20;
  put(d, root + 12, "NAMEHERE");
  d[root + 26] = 2;
  d[root + 28] = 4;
  put(d, root + 32, "\xB1\x83\x4F     X  ");
  d[root + 32 + 11] = 0x20;
  put(d, 11 * 1024, "text");
  auto m = media::open_medium(d, "disk.xdf");
  REQUIRE(m.volumes.at(0).files);
  CHECK(m.volumes[0].files->name() == "FAT12 (Human68k)");
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "LONGFILENAMEHERE.TXT");
  CHECK(list[1].name == "\xEF\xBD\xB1{834F}.X");
  CHECK(file(m, "LONGFILENAMEHERE.TXT") == Bytes{'t', 'e', 'x', 't'});
}

TEST_CASE("Apple: a disk's sectors read back off its cells", "[media][apple-disk]") {
  const auto sectors = numbers(143360);
  const auto disk = devices::apple_disk::Image::load(sectors, "do");
  const auto back = disk.sectors();
  CHECK(back.whole);
  CHECK(back.bytes == sectors);
  const auto small = numbers(819200);
  const auto large = devices::apple_disk::Image::load(small, "po", devices::apple_disk::Medium::Inch35).sectors();
  CHECK(large.whole);
  CHECK(large.bytes == small);
}

TEST_CASE("FAT: an Atari ST disk with what only TOS overlooks", "[media]") {
  // no reserved sectors given, a FAT that starts with neither the disk's kind nor ones, a name filled up with zeros
  Bytes d(737280);
  constexpr std::array<std::uint8_t, 17> kBoot{0, 2, 2, 0, 0, 2, 112, 0, 0xA0, 5, 0, 5, 0, 9, 0, 2, 0};
  std::ranges::copy(kBoot, d.begin() + 11);
  for (const std::size_t fat : {512, 3072}) {
    put(d, fat, "\xF7\xFF\xFF\xFF\xFF\xFF");
  }
  const std::size_t root = 11 * 512;
  put(d, root, "SUPER");
  d[root + 26] = 2;
  d[root + 28] = 4;
  put(d, 18 * 512, "text");
  const auto m = media::open_medium(d, "game.st");
  REQUIRE(m.volumes.at(0).files);
  const auto list = m.volumes[0].files->list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "SUPER");
  CHECK(file(m, "SUPER") == Bytes{'t', 'e', 'x', 't'});
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/filesystems/plus3dos/plus3dos.h"
#include "devices/storage/floppy/formats/atarist/st.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <format>
#include <string_view>

using namespace vitrine;
using media::Certainty;

namespace {

using Bytes = std::vector<std::uint8_t>;

void put(Bytes& d, std::size_t at, std::string_view text) {
  std::ranges::copy(text, d.begin() + static_cast<std::ptrdiff_t>(at));
}
void be32(Bytes& d, std::size_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    d[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
  }
}
Bytes pattern(std::size_t size) {
  Bytes b(size);
  for (std::size_t i = 0; i < size; ++i) {
    b[i] = static_cast<std::uint8_t>(i * 7 + i / 251);
  }
  return b;
}

// The same with TOS's mark on it.
Bytes tos_program(std::size_t size) {
  auto b = pattern(size);
  b[0] = 0x60;
  b[1] = 0x1A;
  return b;
}

// A 1541 disk with one program of 300 bytes over two sectors, 17/0 and 17/10.
Bytes d64(const Bytes& program) {
  Bytes d(174848);
  const std::size_t directory = 357 * 256, data = 336 * 256; // tracks 18 and 17
  d[directory] = 18;
  d[directory + 1] = 1;
  d[directory + 2] = 'A';
  d[directory + 4 * 17] = 19; // free on track 17
  std::fill_n(d.begin() + directory + 0x90, 27, std::uint8_t{0xA0});
  put(d, directory + 0x90, "TEST DISK");
  const auto entry = directory + 256;
  d[entry + 1] = 0xFF;
  d[entry + 2] = 0x82;
  d[entry + 3] = 17;
  std::fill_n(d.begin() + static_cast<std::ptrdiff_t>(entry) + 5, 16, std::uint8_t{0xA0});
  put(d, entry + 5, "A/B GAME");
  d[entry + 30] = 2;
  d[data] = 17;
  d[data + 1] = 10;
  std::copy_n(program.begin(), 254, d.begin() + data + 2);
  d[data + 2560 + 1] = static_cast<std::uint8_t>(program.size() - 254 + 1);
  std::copy(program.begin() + 254, program.end(), d.begin() + data + 2560 + 2);
  return d;
}

void seal(Bytes& d, std::size_t block) { // a header block's checksum
  std::uint32_t sum = 0;
  be32(d, block * 512 + 20, 0);
  for (std::size_t i = 0; i < 512; i += 4) {
    const auto* p = d.data() + block * 512 + i;
    sum += static_cast<std::uint32_t>(p[0]) << 24 | static_cast<std::uint32_t>(p[1]) << 16 |
           static_cast<std::uint32_t>(p[2]) << 8 | p[3];
  }
  be32(d, block * 512 + 20, 0u - sum);
}
void name(Bytes& d, std::size_t block, std::string_view text) {
  d[block * 512 + 432] = static_cast<std::uint8_t>(text.size());
  put(d, block * 512 + 433, text);
}

// An FFS floppy: a folder "S" holding "Startup-Sequence", 700 bytes.
Bytes adf(const Bytes& file) {
  Bytes d(901120);
  put(d, 0, std::string_view("DOS\1", 4));
  const auto header = [&](std::size_t block, std::uint32_t type, std::string_view n) {
    be32(d, block * 512, 2);
    be32(d, block * 512 + 508, type);
    name(d, block, n);
  };
  header(880, 1, "Test");
  be32(d, 880 * 512 + 24, 882);
  header(882, 2, "S");
  be32(d, 882 * 512 + 40, 883);
  header(883, static_cast<std::uint32_t>(-3), "Startup-Sequence");
  be32(d, 883 * 512 + 324, static_cast<std::uint32_t>(file.size()));
  be32(d, 883 * 512 + 308, 884);
  be32(d, 883 * 512 + 304, 890);
  std::copy_n(file.begin(), 512, d.begin() + 884 * 512);
  std::copy(file.begin() + 512, file.end(), d.begin() + 890 * 512);
  for (const std::size_t block : {880, 882, 883}) {
    seal(d, block);
  }
  return d;
}

void be16(Bytes& d, std::size_t at, unsigned v) {
  d[at] = static_cast<std::uint8_t>(v >> 8);
  d[at + 1] = static_cast<std::uint8_t>(v);
}

// A PFS3 volume of 1,000 sectors, its first 100 reserved: a folder "Games" with "One", 700 bytes in two runs, and at
// the top a hard link to it. The anodes are found through the root block, or through a superindex.
Bytes pfs3(const Bytes& file, bool superindex) {
  Bytes d(1000 * 512);
  const std::size_t root = 1024;
  put(d, 0, std::string_view("PFS\1", 4));
  put(d, root, std::string_view("PFS\1", 4));
  be32(d, root + 4, 0x7F | (superindex ? 0x80 : 0));
  d[root + 20] = 4;
  put(d, root + 21, "Work");
  be32(d, root + 52, 99);
  be32(d, root + 56, 2);
  be16(d, root + 64, 1024);
  be32(d, root + 68, 800);
  be32(d, root + 72, 50);
  be32(d, root + 84, 1000);
  be32(d, root + 88, 10);
  const auto block = [](std::size_t sector) { return sector * 512; };
  put(d, block(10), "EX");
  put(d, block(12), "SB");
  put(d, block(14), "IB");
  put(d, block(16), "AB");
  if (superindex) {
    be32(d, block(10) + 64, 12);
    be32(d, block(12) + 12, 14);
  } else {
    be32(d, root + 116, 14);
  }
  be32(d, block(14) + 12, 16);
  const auto anode = [&](std::size_t n, std::uint32_t length, std::uint32_t start, std::uint32_t next) {
    be32(d, block(16) + 16 + 12 * n, length);
    be32(d, block(16) + 16 + 12 * n + 4, start);
    be32(d, block(16) + 16 + 12 * n + 8, next);
  };
  anode(5, 1, 20, 0);
  anode(6, 1, 22, 0);
  anode(7, 1, 500, 8);
  anode(8, 1, 300, 0);
  anode(9, 6, 5, 0); // the link: the object's folder, the link's folder
  const auto entry = [&](std::size_t at, int type, std::uint32_t first, std::size_t size, std::string_view n,
                         unsigned link) {
    const std::size_t length = ((20 + n.size()) & ~std::size_t{1}) + (link != 0 ? 4 : 2);
    d[at] = static_cast<std::uint8_t>(length);
    d[at + 1] = static_cast<std::uint8_t>(type);
    be32(d, at + 2, first);
    be32(d, at + 6, static_cast<std::uint32_t>(size));
    be16(d, at + 10, 5000);
    d[at + 17] = static_cast<std::uint8_t>(n.size());
    put(d, at + 18, n);
    if (link != 0) {
      be16(d, at + length - 4, link);
      be16(d, at + length - 2, 2);
    }
    return at + length;
  };
  put(d, block(20), "DB");
  put(d, block(22), "DB");
  entry(entry(block(20) + 20, 2, 6, 0, "Games", 0), -4, 9, 0, "Link", 7);
  entry(block(22) + 20, -3, 7, file.size(), "One", 0);
  std::copy_n(file.begin(), 512, d.begin() + 500 * 512);
  std::copy(file.begin() + 512, file.end(), d.begin() + 300 * 512);
  return d;
}

const media::FilingSystem& files_of(const media::Medium& m) {
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files != nullptr);
  return *m.volumes[0].files;
}

} // namespace

TEST_CASE("Media: a Commodore disk is known by its directory and its files come off", "[media]") {
  const auto program = pattern(300);
  const auto m = media::open_medium(d64(program), "anything.bin");
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == "d64");
  CHECK(m.matches[0].certainty == Certainty::Contents);
  const auto& files = files_of(m);
  CHECK(files.label() == "TEST DISK");
  CHECK(files.free_bytes() == 19u * 254);
  const auto list = files.list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "A/B GAME");
  CHECK(list[0].kind == "PRG");
  CHECK(list[0].size == 300);
  const auto found = media::find_file(files, "a/b game"); // the slash is part of the name
  REQUIRE(found);
  const auto data = files.read(*found);
  CHECK(data.whole());
  CHECK(data.bytes == program);
}

TEST_CASE("Media: a chain that loops ends, and says so", "[media]") {
  auto d = d64(pattern(300));
  d[336 * 256 + 2560] = 17; // the second sector leads back to the first
  d[336 * 256 + 2560 + 1] = 0;
  const auto m = media::open_medium(std::move(d), "x.d64");
  const auto& files = files_of(m);
  const auto data = files.read(files.list().at(0));
  CHECK_FALSE(data.whole());
  CHECK(data.bytes.size() == 508);
}

TEST_CASE("Media: an Amiga disk's folders and files", "[media]") {
  const auto file = pattern(700);
  auto image = adf(file);
  const auto m = media::open_medium(image, "x.adf");
  CHECK(m.format()->id == "adf");
  CHECK(m.matches[0].certainty == Certainty::Contents);
  const auto& files = files_of(m);
  CHECK(files.name() == "AmigaDOS FFS");
  CHECK(files.label() == "Test");
  const auto top = files.list();
  REQUIRE(top.size() == 1);
  CHECK(top[0].folder);
  const auto found = media::find_file(files, "s/startup-sequence");
  REQUIRE(found);
  CHECK(files.read(*found).bytes == file);
  CHECK_FALSE(media::find_file(files, "s/other"));
  CHECK_FALSE(media::find_file(files, "s/startup-sequence/deeper"));

  // the same disk as a partition of a hard disk: 11 sectors, 2 heads, from cylinder 2
  Bytes disk(2 * 11264);
  disk.insert(disk.end(), image.begin(), image.end());
  put(disk, 0, "RDSK");
  be32(disk, 16, 512);
  be32(disk, 28, 1);
  put(disk, 512, "PART");
  be32(disk, 512 + 16, 0xFFFFFFFF);
  disk[512 + 36] = 3;
  put(disk, 512 + 37, "DH0");
  for (const auto& [n, v] :
       {std::pair{1, 128}, std::pair{3, 2}, std::pair{5, 11}, std::pair{9, 2}, std::pair{10, 81}}) {
    be32(disk, 512 + 128 + 4 * static_cast<std::size_t>(n), static_cast<std::uint32_t>(v));
  }
  put(disk, 512 + 128 + 64, std::string_view("DOS\1", 4));
  const auto hard = media::open_medium(std::move(disk), "x.hdf");
  CHECK(hard.format()->id == "rdb");
  REQUIRE(hard.volumes.size() == 1);
  CHECK(hard.volumes[0].name == "DH0");
  CHECK(hard.volumes[0].type == "DOS\\1");
  const auto& inside = files_of(hard);
  CHECK(inside.read(*media::find_file(inside, "S/Startup-Sequence")).bytes == file);
}

TEST_CASE("Media: a PFS3 volume's folders, files and links", "[media]") {
  const auto file = pattern(700);
  for (const bool superindex : {false, true}) {
    const auto m = media::open_medium(pfs3(file, superindex), "x.hdf");
    const auto& files = files_of(m);
    CHECK(files.name() == "PFS3");
    CHECK(files.label() == "Work");
    CHECK(files.free_bytes() == 750u * 512);
    const auto top = files.list();
    REQUIRE(top.size() == 2);
    CHECK(top[0].folder);
    CHECK(top[1].kind == "hard link");
    CHECK(top[1].size == 700);
    CHECK(files.read(top[1]).bytes == file);
    const auto one = media::find_file(files, "games/one");
    REQUIRE(one);
    CHECK(one->date == "1991-09-10 00:00:00");
    const auto data = files.read(*one);
    CHECK(data.whole());
    CHECK(data.bytes == file);
  }
}

TEST_CASE("Media: a DFS disk, whole, cut short and two-sided", "[media]") {
  const auto file = pattern(300);
  Bytes d(400 * 256);
  put(d, 0, "MYDISC");
  put(d, 8, "GAME   $");
  d[261] = 8;
  d[262] = 1; // 400 sectors
  d[263] = 0x90;
  be16(d, 256 + 8, 0x0019); // &1900, low byte first
  be16(d, 256 + 10, 0x2380);
  be16(d, 256 + 12, 0x2C01);
  d[256 + 15] = 2;
  std::ranges::copy(file, d.begin() + 512);
  const auto check = [&](const media::FilingSystem& files) {
    CHECK(files.name() == "Acorn DFS");
    CHECK(files.label() == "MYDISC");
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "GAME");
    CHECK(list[0].kind == "load &1900, run &8023");
    CHECK(files.read(list[0]).bytes == file);
  };
  check(files_of(media::open_medium(d, "x.ssd")));
  const auto cut = media::open_medium(Bytes(d.begin(), d.begin() + 1024), "x.ssd");
  CHECK(cut.format()->id == "ssd");
  check(files_of(cut));
  Bytes both;
  for (std::size_t at = 0; at < d.size(); at += 2560) {
    both.insert(both.end(), 2560, std::uint8_t{0});
    both.insert(both.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                d.begin() + static_cast<std::ptrdiff_t>(at + 2560));
  }
  const auto two = media::open_medium(both, "x.dsd");
  REQUIRE(two.volumes.size() == 2);
  CHECK(two.volumes[0].files == nullptr);
  REQUIRE(two.volumes[1].files != nullptr);
  check(*two.volumes[1].files);
}

TEST_CASE("Media: a +D disk's files without their headers", "[media]") {
  const auto file = pattern(700);
  Bytes d(819200);
  const auto entry = 256; // the second
  d[entry] = 4;
  put(d, entry + 1, "code      ");
  d[entry + 12] = 2;
  d[entry + 13] = 4;
  d[entry + 14] = 1;
  be16(d, entry + 212, 0xBC02);
  be16(d, entry + 214, 0x0080);
  // track 4 of side 0, then the same track of side 1
  std::copy_n(file.begin(), 501, d.begin() + 8 * 5120 + 9);
  d[8 * 5120 + 510] = 0x84;
  d[8 * 5120 + 511] = 1;
  std::copy(file.begin() + 501, file.end(), d.begin() + 9 * 5120);
  const auto m = media::open_medium(d, "x.mgt");
  CHECK(m.matches[0].certainty == Certainty::Contents);
  const auto& files = files_of(m);
  const auto list = files.list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "code");
  CHECK(list[0].kind == "CODE 32768,700");
  const auto data = files.read(list[0]);
  CHECK(data.whole());
  CHECK(data.bytes == file);
}

TEST_CASE("Media: Apple II disks, with their sectors in either order", "[media]") {
  const auto swapped = [](const Bytes& d) {
    Bytes o(d.size());
    for (std::size_t s = 0; s < d.size() / 256; ++s) {
      const auto n = s % 16, to = s - n + (n == 0 || n == 15 ? n : 15 - n);
      std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(s * 256), 256,
                  o.begin() + static_cast<std::ptrdiff_t>(to * 256));
    }
    return o;
  };
  SECTION("DOS 3.3") {
    const auto file = pattern(300);
    Bytes d(143360);
    const auto place = [](std::size_t track, std::size_t sector) { return (track * 16 + sector) * 256; };
    const auto v = place(17, 0), c = place(17, 15), l = place(18, 1);
    d[v + 1] = 17;
    d[v + 2] = 15;
    d[v + 6] = 254;
    d[v + 0x27] = 122;
    d[v + 0x34] = 35;
    d[v + 0x35] = 16;
    d[v + 0x37] = 1;
    d[v + 0x38] = 0xFF; // eight sectors free on track 0
    d[c + 11] = 18;
    d[c + 12] = 1;
    d[c + 13] = 0x84; // locked, binary
    for (std::size_t i = 0; i < 30; ++i) {
      d[c + 14 + i] = static_cast<std::uint8_t>((i < 5 ? "HELLO"[i] : ' ') | 0x80);
    }
    d[c + 44] = 3;
    d[l + 12] = 19;
    d[l + 13] = 0;
    d[l + 14] = 20;
    d[l + 15] = 5;
    d[place(19, 0) + 1] = 0x20; // to $2000
    d[place(19, 0) + 2] = 300 - 256;
    d[place(19, 0) + 3] = 1;
    std::copy_n(file.begin(), 252, d.begin() + static_cast<std::ptrdiff_t>(place(19, 0)) + 4);
    std::copy(file.begin() + 252, file.end(), d.begin() + static_cast<std::ptrdiff_t>(place(20, 5)));
    for (const auto& image : {d, swapped(d)}) {
      const auto m = media::open_medium(image, "x.dsk");
      const auto& files = files_of(m);
      CHECK(files.name() == "Apple DOS 3.3");
      CHECK(files.free_bytes() == 2048);
      const auto list = files.list();
      REQUIRE(list.size() == 1);
      CHECK(list[0].name == "HELLO");
      CHECK(list[0].kind == "binary A$2000");
      CHECK(files.read(list[0]).bytes == file);
    }
  }
  SECTION("ProDOS") {
    const auto file = pattern(700);
    Bytes d(143360);
    const auto block = [](std::size_t n) { return n * 512; };
    const auto word = [&](std::size_t at, unsigned value) {
      d[at] = static_cast<std::uint8_t>(value);
      d[at + 1] = static_cast<std::uint8_t>(value >> 8);
    };
    d[block(2) + 4] = 0xF4;
    put(d, block(2) + 5, "WORK");
    d[block(2) + 0x23] = 39;
    d[block(2) + 0x24] = 13;
    word(block(2) + 0x27, 6);
    word(block(2) + 0x29, 280);
    d[block(6)] = 0x0F;
    const auto entry = [&](std::size_t at, unsigned storage, std::string_view n, unsigned type, unsigned key,
                           unsigned size) {
      d[at] = static_cast<std::uint8_t>(storage << 4 | n.size());
      put(d, at + 1, n);
      d[at + 0x10] = static_cast<std::uint8_t>(type);
      word(at + 0x11, key);
      word(at + 0x15, size);
      word(at + 0x21, 86 << 9 | 9 << 5 | 15);
    };
    entry(block(2) + 4 + 39, 0xD, "GAMES", 0x0F, 10, 512);
    d[block(10) + 4] = 0xE5;
    entry(block(10) + 4 + 39, 2, "ONE", 0x04, 20, 700);
    d[block(20)] = 50;
    d[block(20) + 1] = 40;
    std::copy_n(file.begin(), 512, d.begin() + static_cast<std::ptrdiff_t>(block(50)));
    std::copy(file.begin() + 512, file.end(), d.begin() + static_cast<std::ptrdiff_t>(block(40)));
    for (const auto& image : {d, swapped(d)}) {
      const auto m = media::open_medium(image, "x.po");
      const auto& files = files_of(m);
      CHECK(files.name() == "ProDOS");
      CHECK(files.label() == "WORK");
      CHECK(files.free_bytes() == 4u * 512);
      const auto one = media::find_file(files, "games/one");
      REQUIRE(one);
      CHECK(one->kind == "TXT");
      CHECK(one->date == "1986-09-15 00:00:00");
      CHECK(files.read(*one).bytes == file);
    }
  }
}

TEST_CASE("Media: Macintosh disks, flat and with folders, and both forks", "[media]") {
  const auto file = pattern(700), resource = pattern(90);
  SECTION("MFS, in a DiskCopy file") {
    Bytes d(409600);
    be16(d, 1024, 0xD2D7);
    be16(d, 1024 + 14, 4);
    be16(d, 1024 + 16, 12);
    be16(d, 1024 + 18, 391);
    be32(d, 1024 + 20, 1024);
    be16(d, 1024 + 28, 16);
    be16(d, 1024 + 34, 100);
    d[1024 + 36] = 4;
    put(d, 1024 + 37, "Disk");
    d[1024 + 64] = 0x00; // block 2 is the last of its chain, and so is block 3
    d[1024 + 65] = 0x10;
    d[1024 + 66] = 0x01;
    const std::size_t e = 4 * 512;
    d[e] = 0x80;
    put(d, e + 2, "TEXTttxt");
    be16(d, e + 22, 2);
    be32(d, e + 24, 700);
    be16(d, e + 32, 3);
    be32(d, e + 34, 90);
    d[e + 50] = 6;
    put(d, e + 51, "Read\x8E!"); // e acute
    std::ranges::copy(file, d.begin() + 16 * 512);
    std::ranges::copy(resource, d.begin() + 18 * 512);
    Bytes copy(84);
    copy[0] = 4;
    be32(copy, 64, 409600);
    copy[82] = 1;
    copy.insert(copy.end(), d.begin(), d.end());
    const auto m = media::open_medium(copy, "x.image");
    CHECK(m.format()->id == "dc42");
    const auto& files = files_of(m);
    CHECK(files.name() == "Macintosh MFS");
    CHECK(files.label() == "Disk");
    const auto list = files.list();
    REQUIRE(list.size() == 2);
    CHECK(list[0].name == "Read\xC3\xA9!");
    CHECK(list[0].kind == "type TEXT, creator ttxt");
    CHECK(files.read(list[0]).bytes == file);
    CHECK(list[1].kind == "resource fork");
    CHECK(files.read(list[1]).bytes == resource);
    CHECK(media::resource_fork(list, list[0]) == &list[1]);
    CHECK(media::resource_fork(list, list[1]) == nullptr);
  }
  SECTION("HFS") {
    Bytes d(819200);
    be16(d, 1024, 0x4244);
    be16(d, 1024 + 18, 1590);
    be32(d, 1024 + 20, 512);
    be16(d, 1024 + 28, 5);
    be16(d, 1024 + 34, 7);
    d[1024 + 36] = 4;
    put(d, 1024 + 37, "Work");
    be32(d, 1024 + 146, 1024); // the catalogue: blocks 10 and 11
    be16(d, 1024 + 150, 10);
    be16(d, 1024 + 152, 2);
    const std::size_t head = 15 * 512, leaf = 16 * 512;
    be32(d, head + 24, 1);
    d[leaf + 8] = 0xFF;
    be16(d, leaf + 10, 2);
    be16(d, leaf + 510, 14);
    const std::size_t folder = leaf + 14; // a key of 6 + 5, then the folder's record
    d[folder] = 11;
    be32(d, folder + 2, 2);
    d[folder + 6] = 5;
    put(d, folder + 7, "Games");
    d[folder + 12] = 1;
    be32(d, folder + 18, 20);
    be16(d, leaf + 508, 14 + 12 + 70);
    const std::size_t one = leaf + 14 + 12 + 70;
    d[one] = 9;
    be32(d, one + 2, 20);
    d[one + 6] = 3;
    put(d, one + 7, "One");
    const auto r = one + 10;
    d[r] = 2;
    be32(d, r + 20, 21);
    be32(d, r + 26, 700);
    be16(d, r + 74, 30); // two runs of a block
    be16(d, r + 76, 1);
    be16(d, r + 78, 40);
    be16(d, r + 80, 1);
    be16(d, leaf + 506, static_cast<unsigned>(r + 102 - leaf));
    std::copy_n(file.begin(), 512, d.begin() + 35 * 512);
    std::copy(file.begin() + 512, file.end(), d.begin() + 45 * 512);
    const auto m = media::open_medium(d, "x.img");
    const auto& files = files_of(m);
    CHECK(files.name() == "Macintosh HFS");
    const auto found = media::find_file(files, "Games/One");
    REQUIRE(found);
    const auto data = files.read(*found);
    CHECK(data.whole());
    CHECK(data.bytes == file);
  }
}

TEST_CASE("Media: the files on tapes", "[media]") {
  const auto file = pattern(700);
  const auto word = [](Bytes& d, std::size_t v) {
    d.push_back(static_cast<std::uint8_t>(v));
    d.push_back(static_cast<std::uint8_t>(v >> 8));
  };
  const auto say = [](Bytes& d, std::string_view s) { d.insert(d.end(), s.begin(), s.end()); };
  const auto add = [](Bytes& d, const Bytes& more) { d.insert(d.end(), more.begin(), more.end()); };
  const auto first = [](const Bytes& image, const char* name) {
    const auto m = media::open_medium(image, name);
    const auto& files = files_of(m);
    const auto list = files.list();
    REQUIRE(!list.empty());
    return std::pair{list[0], files.read(list[0])};
  };
  const auto crc = [](const std::uint8_t* d, std::size_t n, unsigned c) {
    for (std::size_t i = 0; i < n; ++i) {
      c ^= static_cast<unsigned>(d[i]) << 8;
      for (int b = 0; b < 8; ++b) {
        c = (c & 0x8000) != 0 ? (c << 1 ^ 0x1021) & 0xFFFF : c << 1 & 0xFFFF;
      }
    }
    return c;
  };
  SECTION("a Spectrum's, and a block with no header") {
    Bytes d;
    const auto block = [&](Bytes b) {
      std::uint8_t sum = 0;
      for (const auto v : b) {
        sum = static_cast<std::uint8_t>(sum ^ v);
      }
      b.push_back(sum);
      word(d, b.size());
      add(d, b);
    };
    Bytes h = {0, 3};
    say(h, "\x11\x05"
           "Loader  "); // on cyan paper
    word(h, 700);
    word(h, 32768);
    word(h, 0);
    block(h);
    Bytes b = {0xFF};
    add(b, file);
    block(b);
    block({0xFF, 1, 2, 3});
    const auto m = media::open_medium(d, "x.tap");
    const auto& files = files_of(m);
    CHECK(files.name() == "ZX Spectrum tape");
    const auto list = files.list();
    REQUIRE(list.size() == 2);
    CHECK(list[0].name == "Loader");
    CHECK(list[0].kind == "CODE 32768,700");
    CHECK(files.read(list[0]).bytes == file);
    CHECK(files.read(list[0]).whole());
    CHECK(list[1].name == "block 003");
    CHECK(files.read(list[1]).bytes == Bytes{1, 2, 3});
  }
  SECTION("an Electron's, and one with its second block missing") {
    Bytes data;
    for (std::size_t n = 0; n < 3; ++n) {
      const auto size = std::min<std::size_t>(256, 700 - n * 256);
      Bytes h;
      say(h, "GAME");
      h.push_back(0);
      word(h, 0x1900);
      word(h, 0);
      word(h, 0x8023);
      word(h, 0);
      word(h, n);
      word(h, size);
      h.push_back(n == 2 ? 0x80 : 0);
      word(h, 0);
      word(h, 0);
      const auto hc = crc(h.data(), h.size(), 0), dc = crc(file.data() + n * 256, size, 0);
      data.push_back(0x2A);
      add(data, h);
      data.push_back(static_cast<std::uint8_t>(hc >> 8));
      data.push_back(static_cast<std::uint8_t>(hc));
      data.insert(data.end(), file.begin() + static_cast<std::ptrdiff_t>(n * 256),
                  file.begin() + static_cast<std::ptrdiff_t>(n * 256 + size));
      data.push_back(static_cast<std::uint8_t>(dc >> 8));
      data.push_back(static_cast<std::uint8_t>(dc));
    }
    const auto uef = [&](const Bytes& bytes) {
      Bytes d;
      say(d, "UEF File!");
      d.push_back(0);
      word(d, 0x0A);
      word(d, 0x100);
      word(d, bytes.size());
      word(d, bytes.size() >> 16);
      add(d, bytes);
      return d;
    };
    const auto [e, read] = first(uef(data), "x.uef");
    CHECK(e.name == "GAME");
    CHECK(e.kind == "load &001900, run &008023");
    CHECK(read.whole());
    CHECK(read.bytes == file);
    Bytes cut = data;
    cut.erase(cut.begin() + 282, cut.begin() + 564);
    const auto [part, short_read] = first(uef(cut), "x.uef");
    CHECK(part.name == "GAME");
    CHECK(short_read.problem == "its last blocks are missing");
  }
  SECTION("a Dragon's, whose bytes start in the middle of an image's") {
    Bytes plain(32, 0x55);
    const auto block = [&](std::uint8_t type, const Bytes& body) {
      unsigned sum = type + static_cast<unsigned>(body.size());
      for (const auto v : body) {
        sum += v;
      }
      add(plain, {0x55, 0x3C, type, static_cast<std::uint8_t>(body.size())});
      add(plain, body);
      add(plain, {static_cast<std::uint8_t>(sum), 0x55});
    };
    Bytes h;
    say(h, "MAZE    ");
    add(h, {2, 0, 0, 0x30, 0x10, 0x30, 0x00});
    block(0, h);
    for (std::size_t at = 0; at < 700; at += 255) {
      block(1, Bytes(file.begin() + static_cast<std::ptrdiff_t>(at),
                     file.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(700, at + 255))));
    }
    block(0xFF, {});
    Bytes moved(plain.size() + 1);
    for (std::size_t i = 0; i < plain.size(); ++i) {
      moved[i] = static_cast<std::uint8_t>(moved[i] | plain[i] << 3);
      moved[i + 1] = static_cast<std::uint8_t>(plain[i] >> 5);
    }
    for (const auto& image : {plain, moved}) {
      const auto [e, read] = first(image, "x.cas");
      CHECK(e.name == "MAZE");
      CHECK(e.kind == "machine code &H3000, run &H3010");
      CHECK(read.whole());
      CHECK(read.bytes == file);
    }
  }
  SECTION("a CPC's, in blocks of 2K") {
    const auto large = pattern(3000);
    Bytes d;
    say(d, "ZXTape!\x1A\x01\x14");
    const auto block = [&](std::uint8_t mark, const Bytes& bytes) {
      Bytes b = {mark};
      for (std::size_t at = 0; at < bytes.size(); at += 256) {
        Bytes part(256);
        std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), std::min<std::size_t>(256, bytes.size() - at),
                    part.begin());
        const auto c = crc(part.data(), 256, 0xFFFF) ^ 0xFFFF;
        add(b, part);
        b.push_back(static_cast<std::uint8_t>(c >> 8));
        b.push_back(static_cast<std::uint8_t>(c));
      }
      add(b, {0xFF, 0xFF, 0xFF, 0xFF});
      d.push_back(0x11);
      for (const auto v : {2168, 667, 735, 855, 1710, 4096}) {
        word(d, static_cast<std::size_t>(v));
      }
      d.push_back(8);
      word(d, 1000);
      word(d, b.size());
      d.push_back(0);
      add(d, b);
    };
    for (std::size_t n = 0; n < 2; ++n) {
      const auto size = n == 0 ? 2048u : 952u;
      Bytes h(64);
      put(h, 0, "GAME");
      h[16] = static_cast<std::uint8_t>(n + 1);
      h[17] = n == 1 ? 0xFF : 0;
      h[18] = 2;
      h[19] = static_cast<std::uint8_t>(size);
      h[20] = static_cast<std::uint8_t>(size >> 8);
      h[22] = 0x40;
      h[23] = n == 0 ? 0xFF : 0;
      block(0x2C, h);
      block(0x16, Bytes(large.begin() + (n == 0 ? 0 : 2048), n == 0 ? large.begin() + 2048 : large.end()));
    }
    const auto [e, read] = first(d, "x.cdt");
    CHECK(e.name == "GAME");
    CHECK(e.kind == "binary &4000, entry &0000");
    CHECK(read.whole());
    CHECK(read.bytes == large);
  }
}

TEST_CASE("Media: an Atari 8-bit's disk, in single and double density", "[media]") {
  const auto file = pattern(300);
  for (const std::size_t size : {std::size_t{128}, std::size_t{256}}) {
    const auto place = [&](std::size_t sector) {
      return 16 + (size == 128 || sector <= 3 ? (sector - 1) * 128 : 384 + (sector - 4) * 256);
    };
    Bytes d(place(721));
    d[0] = 0x96;
    d[1] = 0x02;
    d[4] = static_cast<std::uint8_t>(size);
    d[5] = static_cast<std::uint8_t>(size >> 8);
    const auto map = place(360);
    d[map] = 2;
    d[map + 1] = 0xC3; // 707 sectors, 700 of them free
    d[map + 2] = 0x02;
    d[map + 3] = 0xBC;
    d[map + 4] = 0x02;
    const auto e = place(361) + 16; // the second entry, after a deleted one
    d[place(361)] = 0x80;
    d[e] = 0x62;
    d[e + 1] = static_cast<std::uint8_t>(size == 128 ? 3 : 2);
    d[e + 3] = 10;
    put(d, e + 5, "GAME    BAS");
    const std::size_t each = size - 3;
    for (std::size_t n = 0; n * each < 300; ++n) {
      const auto at = place(10 + n * 7), used = std::min<std::size_t>(each, 300 - n * each);
      std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(n * each), used,
                  d.begin() + static_cast<std::ptrdiff_t>(at));
      d[at + size - 3] = 1 << 2;
      d[at + size - 2] = static_cast<std::uint8_t>((n + 1) * each < 300 ? 17 + n * 7 : 0);
      d[at + size - 1] = static_cast<std::uint8_t>(used);
    }
    const auto m = media::open_medium(d, "x.atr");
    const auto& files = files_of(m);
    CHECK(files.name() == "Atari DOS 2");
    CHECK(files.free_bytes() == 700 * each);
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "GAME.BAS");
    CHECK(list[0].attributes == "locked");
    CHECK(list[0].size == 300);
    CHECK(files.read(list[0]).bytes == file);
  }
}

TEST_CASE("Media: a CD's files", "[media]") {
  const auto file = pattern(3000);
  Bytes d(24 * 2048);
  const auto record = [&](std::size_t at, std::uint8_t where, std::uint32_t size, bool folder, std::string_view name) {
    const auto length = (33 + name.size() + 1) & ~std::size_t{1};
    d[at] = static_cast<std::uint8_t>(length);
    d[at + 2] = where;
    d[at + 10] = static_cast<std::uint8_t>(size);
    d[at + 11] = static_cast<std::uint8_t>(size >> 8);
    d[at + 18] = 94;
    d[at + 19] = 3;
    d[at + 20] = 10;
    d[at + 25] = folder ? 2 : 0;
    d[at + 32] = static_cast<std::uint8_t>(name.size());
    put(d, at + 33, name);
    return at + length;
  };
  const std::size_t head = 16 * 2048;
  d[head] = 1;
  put(d, head + 1, "CD001");
  put(d, head + 40, "MYDISC                          ");
  record(head + 156, 20, 2048, true, std::string_view("\0", 1));
  d[head + 2048] = 255;
  put(d, head + 2049, "CD001");
  record(record(20 * 2048, 20, 2048, true, std::string_view("\0", 1)), 21, 2048, true, "DATA");
  record(21 * 2048, 22, 3000, false, "README.TXT;1");
  std::ranges::copy(file, d.begin() + 22 * 2048);
  const auto m = media::open_medium(d, "x.iso");
  CHECK(m.format()->id == "iso");
  const auto& files = files_of(m);
  CHECK(files.label() == "MYDISC");
  const auto found = media::find_file(files, "data/readme.txt");
  REQUIRE(found);
  CHECK(found->date == "1994-03-10 00:00:00");
  CHECK(files.read(*found).bytes == file);
}

TEST_CASE("Media: a FAT disk's files, and damage that is told", "[media]") {
  const auto program = tos_program(5000);
  const auto image = devices::st_program_disc(program);
  const auto m = media::open_medium(image, "x.st");
  CHECK(m.format()->id == "sectors");
  CHECK(m.matches[0].certainty == Certainty::Contents);
  const auto& files = files_of(m);
  CHECK(files.name() == "FAT12");
  const auto top = files.list();
  REQUIRE(top.size() == 1);
  CHECK(top[0].name == "AUTO");
  const auto inside = files.list(&top[0]);
  REQUIRE(inside.size() == 1);
  const auto data = files.read(inside[0]);
  CHECK(data.whole());
  CHECK(data.bytes == program);
  CHECK(files.free_bytes().value() > 700'000);
}

TEST_CASE("Media: an FLP's files are those of the sectors after its header", "[media]") {
  const auto program = tos_program(5000);
  std::vector<std::uint8_t> image{'P', 'C', 'M', 0, 0, 2, 0, 80, 0, 9, 0, 0, 2};
  const auto sectors = devices::st_program_disc(program);
  REQUIRE(sectors.size() == 737280);
  image.insert(image.end(), sectors.begin(), sectors.end());
  const auto m = media::open_medium(image, "x.flp");
  CHECK(m.format()->id == "pcmflp");
  const auto& files = files_of(m);
  const auto top = files.list();
  REQUIRE(top.size() == 1);
  const auto inside = files.list(&top[0]);
  REQUIRE(inside.size() == 1);
  CHECK(files.read(inside[0]).bytes == program);
}

TEST_CASE("Media: Microsoft's disk BASICs", "[media]") {
  // A Color Computer's disk: HELLO.BAS in blocks 33 and 34 (which lie either side of the directory's track), ten
  // sectors, the last with 7 bytes in use.
  std::vector<std::uint8_t> disk(161280, 0xFF);
  constexpr std::size_t kTrack = 18 * 256;
  const auto put = [&](std::size_t at, std::string_view text) {
    std::ranges::copy(text, disk.begin() + static_cast<std::ptrdiff_t>(at));
  };
  disk[17 * kTrack + 256 + 33] = 34;
  disk[17 * kTrack + 256 + 34] = 0xC1;
  const std::size_t entry = 17 * kTrack + 512;
  std::fill_n(disk.begin() + static_cast<std::ptrdiff_t>(entry), 32, std::uint8_t{0});
  put(entry, "HELLO   BAS");
  disk[entry + 13] = 33;
  disk[entry + 15] = 7;
  put(16 * kTrack + 9 * 256, "first");
  put(18 * kTrack, "seventh");
  const auto coco = media::open_medium(disk, "game.dsk");
  REQUIRE(coco.volumes.size() == 1);
  REQUIRE(coco.volumes[0].files != nullptr);
  CHECK(coco.volumes[0].files->name() == "Color Computer Disk BASIC");
  CHECK(coco.volumes[0].files->free_bytes() == 66 * 9 * 256);
  auto files = coco.volumes[0].files->list();
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "HELLO.BAS");
  CHECK(files[0].kind == "BASIC");
  CHECK(files[0].size == 9 * 256 + 7);
  const auto data = coco.volumes[0].files->read(files[0]);
  CHECK(data.whole());
  CHECK(std::string(data.bytes.begin(), data.bytes.begin() + 5) == "first");
  CHECK(std::string(data.bytes.end() - 7, data.bytes.end()) == "seventh");
  // A chain that goes round in a ring is no file, and with nothing else on it, no such disk.
  disk[17 * kTrack + 256 + 34] = 33;
  const auto broken = media::open_medium(disk, "game.dsk");
  CHECK(std::ranges::none_of(broken.volumes, [](const auto& v) { return v.files != nullptr; }));

  // An FM-7's: blocks of 2 KB from the third cylinder, a count of sectors one less, no extension, katakana.
  devices::FluxDisk fm7;
  for (int track = 0; track < 80; ++track) {
    std::vector<devices::TrackSector> sectors;
    for (int r = 1; r <= 16; ++r) {
      devices::TrackSector s;
      s.c = static_cast<std::uint8_t>(track / 2);
      s.h = static_cast<std::uint8_t>(track % 2);
      s.r = static_cast<std::uint8_t>(r);
      s.n = 1;
      s.data.assign(256, 0xFF);
      if (track == 2 && r == 1) {
        s.data[0] = 0;
        s.data[5] = 0xC0;
      } else if (track == 2 && r == 4) {
        std::fill_n(s.data.begin(), 32, std::uint8_t{0});
        std::ranges::copy(std::string_view("\xB1\xB2      ", 8), s.data.begin());
        s.data[11] = 2;
      } else if (track == 4 && r == 1) {
        s.data[0] = 0x42;
      }
      sectors.push_back(std::move(s));
    }
    fm7.set_track(track / 2, track % 2, devices::mfm_format::build_standard_track(sectors, 54));
  }
  const auto one = devices::d88_from_flux(fm7);
  const auto single = media::open_medium(one, "game.d77");
  REQUIRE(single.volumes.size() == 1);
  REQUIRE(single.volumes[0].files != nullptr);
  CHECK(single.volumes[0].files->name() == "F-BASIC (FM-7)");
  files = single.volumes[0].files->list();
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "\xEF\xBD\xB1\xEF\xBD\xB2"); // half-width A and I
  CHECK(files[0].size == 256);
  CHECK(single.volumes[0].files->read(files[0]).bytes[0] == 0x42);

  // Two disks in one file.
  auto two = one;
  two.insert(two.end(), one.begin(), one.end());
  const auto joined = media::open_medium(two, "game.d77");
  REQUIRE(joined.format() != nullptr);
  CHECK(joined.format()->id == "d88");
  REQUIRE(joined.volumes.size() == 2);
  CHECK(joined.volumes[1].name == "disk 2");
  REQUIRE(joined.volumes[1].files != nullptr);
  CHECK(joined.volumes[1].files->list().size() == 1);
}

TEST_CASE("Media: a PC-98's hard disks, by their headers and their partition table", "[media]") {
  const auto put = [](std::vector<std::uint8_t>& to, std::size_t at, std::uint32_t value, std::size_t bytes) {
    for (std::size_t i = 0; i < bytes; ++i) {
      to[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
  };
  constexpr std::size_t kSector = 512;
  constexpr std::size_t kCylinder = kSector * 17 * 8;
  const auto program = tos_program(5000);
  const auto volume = devices::st_program_disc(program); // a FAT volume, which starts on cylinder 1
  std::vector<std::uint8_t> disk(kCylinder * 20);
  std::ranges::copy(std::string_view("IPL1"), disk.begin() + 4);
  disk[kSector] = 0xA1;
  disk[kSector + 1] = 0x81;
  put(disk, kSector + 10, 1, 2);
  put(disk, kSector + 14, 12, 2);
  std::ranges::copy(std::string_view("MS-DOS 6.20     "), disk.begin() + kSector + 16);
  std::ranges::copy(volume, disk.begin() + kCylinder);

  std::vector<std::uint8_t> hdi(4096);
  put(hdi, 8, 4096, 4);
  put(hdi, 12, static_cast<std::uint32_t>(disk.size()), 4);
  put(hdi, 16, kSector, 4);
  put(hdi, 20, 17, 4);
  put(hdi, 24, 8, 4);
  put(hdi, 28, 20, 4);
  hdi.insert(hdi.end(), disk.begin(), disk.end());

  std::vector<std::uint8_t> nhd(512);
  std::ranges::copy(std::string_view("T98HDDIMAGE.R0"), nhd.begin());
  put(nhd, 0x110, 512, 4);
  put(nhd, 0x114, 20, 4);
  put(nhd, 0x118, 8, 2);
  put(nhd, 0x11A, 17, 2);
  put(nhd, 0x11C, kSector, 2);
  nhd.insert(nhd.end(), disk.begin(), disk.end());

  for (const auto& [image, id] : {std::pair{hdi, "hdi"}, std::pair{nhd, "nhd"}}) {
    CAPTURE(id);
    const auto m = media::open_medium(image, "disk.bin"); // the name says nothing
    REQUIRE(m.format() != nullptr);
    CHECK(m.format()->id == id);
    REQUIRE(m.volumes.size() == 1);
    CHECK(m.volumes[0].name == "MS-DOS 6.20");
    CHECK(m.volumes[0].offset == kCylinder);
    CHECK(m.volumes[0].size == kCylinder * 12);
    REQUIRE(m.volumes[0].files != nullptr);
    const auto top = m.volumes[0].files->list();
    REQUIRE(top.size() == 1);
    const auto inside = m.volumes[0].files->list(&top[0]);
    REQUIRE(inside.size() == 1);
    CHECK(m.volumes[0].files->read(inside[0]).bytes == program);
  }
  // A header that doesn't fit the file isn't believed.
  hdi.resize(hdi.size() - 512);
  const auto cut = media::open_medium(hdi, "disk.bin");
  CHECK((cut.format() == nullptr || cut.format()->id != "hdi"));
}

TEST_CASE("Media: a +3 disk's files with their headers", "[media]") {
  const auto code = pattern(2000);
  const auto dsk = devices::plus3dos::make_disk({{"game.bin", devices::plus3dos::FileType::Code, code, 32768, 32768}});
  const auto m = media::open_medium(dsk, "x.dsk");
  CHECK(m.format()->id == "edsk");
  REQUIRE(m.layout);
  CHECK(m.layout->sectors == 9);
  CHECK(m.layout->first_sector == 1);
  const auto& files = files_of(m);
  const auto list = files.list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "GAME.BIN");
  CHECK(list[0].kind == "+3DOS CODE 32768,2000");
  const auto data = files.read(list[0]);
  REQUIRE(data.bytes.size() == 2128);
  CHECK(std::equal(code.begin(), code.end(), data.bytes.begin() + 128));
}

TEST_CASE("Media: a blank disk reads back empty, with its machine's free space", "[media]") {
  struct Expected {
    std::string_view id;
    std::uint64_t free;
    std::string_view label;
  };
  const std::vector<Expected> expected = {
      {"c64", 664 * 254, "MY DISK"},
      {"c128", 1328 * 254, "MY DISK"},
      {"1581", 3160 * 254, "MY DISK"},
      {"amiga", 1756 * 512, "My disk"},
      {"amiga-ofs", 1756 * 488, "My disk"},
      {"st", 711 * 1024, "MY DISK"},
      {"msx", 713 * 1024, "MY DISK"},
      {"msx-ss", 354 * 1024, "MY DISK"},
      {"pc-160", 313 * 512, "MY DISK"},
      {"pc-180", 351 * 512, "MY DISK"},
      {"pc-320", 315 * 1024, "MY DISK"},
      {"pc-360", 354 * 1024, "MY DISK"},
      {"pc-720", 713 * 1024, "MY DISK"},
      {"pc-1200", 2371 * 512, "MY DISK"},
      {"pc-1440", 2847 * 512, "MY DISK"},
      {"plus3", 173 * 1024, ""},
      {"cpc", 178 * 1024, ""},
      {"trdos", 2544 * 256, "MY DISK"},
      {"plusd", 1560 * 510, ""},
      {"bbc", 798 * 256, "MY DISK"},
      {"bbc-ds", 798 * 256, "MY DISK"},
      {"adfs-m", 1273 * 256, "MY DISK"},
      {"adfs-l", 2553 * 256, "MY DISK"},
      {"adfs-d", 3188 * 256, "MY DISK"},
      {"dragon", 684 * 256, ""},
      {"dragon-ds", 2844 * 256, ""},
      {"os9", 1414 * 256, "My disk"},
      {"prodos", 273 * 512, "MY.DISK"},
      {"prodos-800", 1593 * 512, "MY.DISK"},
      {"mdr", 254 * 512, "MY DISK"},
      {"opd", 712 * 256, "MY DISK"},
      {"d80", 1426 * 512, "MY DISK"},
      {"ql", 1434 * 512, "MY DISK"},
      {"coco", 68 * 9 * 256, ""},
      {"sparta", 713 * 128, "MY DISK"},
      {"ti99", 358 * 256, "MY DISK"},
      {"ti99-ds", 718 * 256, "MY DISK"},
      {"adam", 158 * 1024, "MY DISK"},
      {"adam-ddp", 254 * 1024, "MY DISK"},
      {"ucsd", 274 * 512, "MYDISK"},
      {"flex", 390 * 256, "MY DISK"},
      {"northstar", 346 * 512, ""},
  };
  for (const auto& e : expected) {
    INFO(e.id);
    const auto* blank = media::find_blank(e.id);
    REQUIRE(blank != nullptr);
    const auto m = media::open_medium(media::make_blank(*blank, {"My disk", 77}), "x." + std::string(blank->extension));
    INFO(m.problem);
    REQUIRE_FALSE(m.volumes.empty());
    REQUIRE(m.volumes[0].files != nullptr);
    const auto& files = *m.volumes[0].files;
    INFO(files.name());
    CHECK(files.list().empty());
    CHECK(files.free_bytes().value_or(0) == e.free);
    CHECK(files.label() == e.label);
    if (e.id == "adfs-m" || e.id == "adfs-l") {
      CHECK(files.name() == "ADFS");
    } else if (e.id == "adfs-d") {
      CHECK(files.name() == "ADFS (D)");
    }
  }
  for (const auto& blank : media::blanks()) { // every one can be made, and has a name of its own
    INFO(blank.id);
    CHECK((!media::make_blank(blank, {}).empty() || blank.id == "tap"));
    CHECK(media::find_blank(blank.id) == &blank);
  }
}

TEST_CASE("Media: a disk goes to another format and back with nothing lost", "[media]") {
  const auto program = pattern(5000);
  const auto st = devices::st_program_disc(tos_program(5000));
  for (const auto* to : {"msa", "hfe", "edsk", "st"}) {
    INFO(to);
    const auto there = media::convert(media::open_medium(st, "x.st"), *media::find_target(to));
    CHECK(there.losses.empty());
    const auto m = media::open_medium(there.image, std::string("x.") + std::string(media::find_target(to)->extension));
    const auto back = media::convert(m, *media::find_target("st"));
    CHECK(back.losses.empty());
    CHECK(back.image == st);
  }
  const auto c64 = d64(pattern(300));
  for (const auto* to : {"g64", "p64"}) {
    INFO(to);
    const auto there = media::convert(media::open_medium(c64, "x.d64"), *media::find_target(to));
    CHECK(there.losses.empty());
    const auto m = media::open_medium(there.image, std::string("x.") + to);
    CHECK(media::convert(m, *media::find_target("d64")).image == c64);
  }
  CHECK_THROWS(media::convert(media::open_medium(c64, "x.d64"), *media::find_target("st")));
  CHECK(media::find_target("mp3") == nullptr);
}

TEST_CASE("Media: what a format can't hold is said", "[media]") {
  // a track with a deleted sector, one with a wrong checksum and one that reads differently each time
  std::vector<devices::TrackSector> sectors(9);
  for (int i = 0; i < 9; ++i) {
    auto& s = sectors[static_cast<std::size_t>(i)];
    s.r = static_cast<std::uint8_t>(i + 1);
    s.n = 2;
    s.data.assign(512, static_cast<std::uint8_t>(i));
  }
  sectors[1].deleted = true;
  sectors[2].data_crc_error = true;
  sectors[3].weak_copies = {Bytes(512, 0x11), Bytes(512, 0xE7)};
  sectors[3].data_crc_error = true;
  devices::FluxDisk disk;
  disk.set_track(0, 0, devices::mfm_format::build_standard_track(sectors));
  const auto m = media::open_medium(devices::edsk_from_flux(disk), "x.dsk");
  CHECK(media::convert(m, *media::find_target("edsk")).losses.empty());
  CHECK(media::convert(m, *media::find_target("hfe")).losses.empty());
  std::string losses;
  for (const auto& loss : media::convert(m, *media::find_target("mgt")).losses) {
    losses += loss + "\n";
  }
  INFO(losses);
  CHECK(losses.find("deleted") != std::string::npos);
  CHECK(losses.find("damaged") != std::string::npos);
  CHECK(losses.find("differently each time") != std::string::npos);
  // it refuses rather than making zeros of them
  const auto st = media::convert(m, *media::find_target("st"));
  CHECK(st.image.empty());
  CHECK_FALSE(st.losses.empty());
}

TEST_CASE("Media: what isn't known isn't guessed at", "[media]") {
  CHECK(media::open_medium(pattern(1000), "x.xyz").matches.empty());
  const auto bin = media::open_medium(pattern(1000), "x.bin"); // a ROM goes by that name, and nothing more is said
  REQUIRE(bin.matches.size() == 1);
  CHECK(bin.matches[0].format->id == "rom");
  CHECK(bin.matches[0].certainty == Certainty::Name);
  // the right size for several disks, with nothing on it: likely, never certain
  const auto m = media::open_medium(Bytes(819200, 0x55), "x.img");
  REQUIRE_FALSE(m.matches.empty());
  CHECK(m.matches[0].certainty == Certainty::Size);
  CHECK(m.matches.size() > 1);
  // the right size under another's name: no more than possible
  CHECK(media::open_medium(Bytes(174848, 0x55), "x.tar").matches.at(0).certainty == Certainty::Possible);
  REQUIRE(m.volumes.size() == 1);
  CHECK(m.volumes[0].files == nullptr);
}

TEST_CASE("Media: images cut short or altered never bring it down", "[media]") {
  const std::vector<std::pair<Bytes, std::string>> images = {
      {d64(pattern(300)), "x.d64"},
      {adf(pattern(700)), "x.adf"},
      {pfs3(pattern(700), true), "x.hdf"},
      {devices::st_program_disc(tos_program(5000)), "x.st"},
      {devices::plus3dos::make_disk({{"a.bin", devices::plus3dos::FileType::Code, pattern(2000), 32768, 32768}}),
       "x.dsk"}};
  std::uint32_t random = 1;
  const auto next = [&] { return random = random * 1664525 + 1013904223; };
  const auto exercise = [](Bytes d, const std::string& file) {
    const auto m = media::open_medium(std::move(d), file);
    for (const auto& v : m.volumes) {
      if (v.files != nullptr) {
        (void)v.files->free_bytes();
        for (const auto& e : v.files->list()) {
          (void)(e.folder ? v.files->list(&e).size() : v.files->read(e).bytes.size());
        }
      }
    }
  };
  for (const auto& [image, file] : images) {
    for (int i = 0; i < 12; ++i) {
      exercise(Bytes(image.begin(), image.begin() + next() % static_cast<std::ptrdiff_t>(image.size())), file);
      auto altered = image;
      for (int n = 0; n < 200; ++n) {
        altered[next() % altered.size()] = static_cast<std::uint8_t>(next() >> 16);
      }
      exercise(std::move(altered), file);
    }
  }
  SUCCEED();
}

TEST_CASE("Media: a name from a disk can't leave the folder it is copied to", "[media]") {
  CHECK(media::safe_file_name("GAME.BIN") == "GAME.BIN");
  CHECK(media::safe_file_name("../../x") == ".._.._x");
  CHECK(media::safe_file_name("..") == "._");
  CHECK(media::safe_file_name("C:\\x") == "C__x");
  CHECK(media::safe_file_name("con.txt") == "_con.txt");
  CHECK(media::safe_file_name("COM1") == "_COM1");
  CHECK(media::safe_file_name("") == "_");
}

// Memory cards and consoles' memories hold saved games, no other files. Their own tests have those.
static bool takes_saves_alone(std::string_view id) {
  return id == "psx-card" || id == "vmu" || id.starts_with("mega-cd-") || id.starts_with("saturn-");
}

TEST_CASE("Media: files are added to a disk, renamed and deleted, and all of it reads back", "[media][edit]") {
  const auto contents = [](std::size_t size, unsigned seed) {
    std::vector<std::uint8_t> v(size);
    for (std::size_t i = 0; i < size; ++i) {
      v[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + seed);
    }
    return v;
  };
  int kinds = 0;
  for (const auto& blank : vitrine::media::blanks()) {
    const auto name = "disk." + std::string(blank.extension);
    const auto empty = vitrine::media::open_medium(vitrine::media::make_blank(blank, {}), name);
    if (empty.volumes.empty() || empty.volumes[0].files == nullptr || !empty.volumes[0].files->can_change()) {
      continue;
    }
    if (takes_saves_alone(blank.id)) {
      continue;
    }
    ++kinds;
    INFO(std::string(blank.id));
    for (std::size_t volume = 0; volume < empty.volumes.size(); ++volume) {
      vitrine::media::ImageEdit edit(empty);
      const auto free = [&] { return edit.medium().volumes[volume].files->free_bytes(); };
      const auto all_free = free();
      const std::vector<std::size_t> sizes = {0, 1, 128, 254, 255, 256, 508, 512, 513, 5000, 20000};
      std::vector<std::string> names;
      for (const auto size : sizes) {
        names.push_back(edit.add(volume, "", {std::format("file{}", size), contents(size, 1), {}, {}}));
      }
      CHECK(names[9].starts_with("FILE50") == !names[9].starts_with("file50"));
      CHECK(*free() + 26000 < *all_free);
      // the same name again, and a name that isn't there
      CHECK_THROWS(edit.add(volume, "", {names[9], {}, {}, {}}));
      CHECK_THROWS(edit.remove(volume, "nothing"));
      CHECK_THROWS(edit.rename(volume, names[3], names[4]));
      CHECK(edit.rename(volume, names[3], "other").size() >= 5);
      edit.remove(volume, names[9]); // its place is taken by a smaller and a larger one
      (void)edit.add(volume, "", {"small", contents(300, 2), {}, {}});
      const auto large_name = edit.add(volume, "", {"large", contents(9000, 3), {}, {}});

      const auto image = edit.image(); // which reads it back and compares
      const auto again = vitrine::media::open_medium(image, name);
      const auto& files = *again.volumes[volume].files;
      CHECK(files.list().size() == sizes.size() + 1);
      const auto large = vitrine::media::find_file(files, large_name);
      REQUIRE(large);
      auto read = files.read(*large);
      CHECK(read.whole());
      CHECK(read.bytes.size() >= 9000);
      read.bytes.resize(9000);
      CHECK(read.bytes == contents(9000, 3));

      // filled until it takes no more, and nothing on it suffers
      int more = 0;
      try {
        for (; more < 1000; ++more) {
          (void)edit.add(volume, "", {std::format("m{}", more), contents(30000, 4), {}, {}});
        }
      } catch (const std::runtime_error&) {
      }
      CHECK(more > 0);
      CHECK(more < 1000);
      (void)edit.image();
      // and emptied, which gives all of it back but what the directory grew by
      std::vector<std::string> on_it;
      for (const auto& f : edit.medium().volumes[volume].files->list()) {
        on_it.push_back(f.name);
      }
      for (const auto& f : on_it) {
        edit.remove(volume, f);
      }
      CHECK(edit.medium().volumes[volume].files->list().empty());
      // SpartaDOS's and the QL's directories are files like others, which got longer and stay so
      const auto grown = blank.id == "sparta" ? 256u : blank.id == "ql" ? 3 * 512u : blank.id == "ql-mdv" ? 512u : 0u;
      CHECK(*free() == *all_free - grown);
      (void)edit.image();
    }
  }
  CHECK(kinds == 50);
}

TEST_CASE("Media: a BBC disc's image that stops after its last file grows when one is added", "[media][edit]") {
  auto image = vitrine::media::make_blank(*vitrine::media::find_blank("bbc"), {});
  {
    vitrine::media::ImageEdit first(vitrine::media::open_medium(image, "disc.ssd"));
    (void)first.add(0, "", {"FIRST", std::vector<std::uint8_t>(300, 5), {}, {}});
    image = first.image();
    image.resize(4 * 256);
  }
  vitrine::media::ImageEdit edit(vitrine::media::open_medium(image, "disc.ssd"));
  (void)edit.add(0, "", {"HELLO", std::vector<std::uint8_t>(1000, 7), "load &FF1900, run &FF8023", {}});
  const auto changed = edit.image();
  CHECK(changed.size() == 8 * 256);
  const auto again = vitrine::media::open_medium(changed, "disc.ssd");
  const auto files = again.volumes[0].files->list();
  REQUIRE(files.size() == 2);
  CHECK(files[1].kind == "load &FF1900, run &FF8023");
}

TEST_CASE("Media: folders are made, filled and deleted", "[media][edit]") {
  for (const auto* id :
       {"pc-360", "st", "msx", "pc-1440", "amiga", "amiga-ofs", "prodos", "prodos-800", "os9", "sparta"}) {
    INFO(id);
    const auto* blank = vitrine::media::find_blank(id);
    REQUIRE(blank != nullptr);
    const auto name = "disk." + std::string(blank->extension);
    vitrine::media::ImageEdit edit(vitrine::media::open_medium(vitrine::media::make_blank(*blank, {}), name));
    const auto free = edit.medium().volumes[0].files->free_bytes();
    const auto folder = edit.make_folder(0, "", "tools");
    const auto deep = edit.make_folder(0, folder, "deep");
    CHECK_THROWS(edit.make_folder(0, "", "tools"));
    for (int i = 0; i < 150; ++i) { // more than a cluster's or a block's worth of names
      (void)edit.add(0, "Tools/deep", {std::format("f{}.txt", i), {1, 2, 3}, {}, "1991-02-03 04:05:06"});
    }
    (void)edit.add(0, "tools", {"readme.txt", {4, 5}, {}, {}});
    (void)edit.rename(0, "tools/deep", "deeper");
    CHECK_THROWS(edit.remove(0, "tools"));
    CHECK_THROWS(edit.add(0, "nowhere", {"x", {}, {}, {}}));
    const auto again = vitrine::media::open_medium(edit.image(), name);
    const auto f = vitrine::media::find_file(*again.volumes[0].files, "tools/deeper/f149.txt");
    REQUIRE(f);
    CHECK(f->date.starts_with("1991-02-03 04:05"));
    for (int i = 0; i < 150; ++i) {
      edit.remove(0, std::format("tools/deeper/f{}.txt", i));
    }
    edit.remove(0, "tools/deeper");
    edit.remove(0, "tools/readme.txt");
    edit.remove(0, "tools");
    CHECK(edit.medium().volumes[0].files->list().empty());
    CHECK(edit.medium().volumes[0].files->free_bytes() == free);
    (void)edit.image();
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/filesystems/plus3dos/plus3dos.h"
#include "devices/storage/floppy/formats/atarist/st.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

TEST_CASE("Media: what isn't known isn't guessed at", "[media]") {
  CHECK(media::open_medium(pattern(1000), "x.bin").matches.empty());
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

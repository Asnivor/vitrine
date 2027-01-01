// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/ccvf/ccvf.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/dti/dti.h"
#include "devices/storage/floppy/formats/larken/larken.h"
#include "devices/storage/floppy/formats/mac/mac_disk.h"
#include "devices/storage/floppy/formats/sorcerer/sorcerer_formats.h"
#include "devices/storage/floppy/formats/vtech/vtech_disk.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/quickdisk/quickdisk.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/registry/formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes numbers(std::size_t count, unsigned seed = 5) {
  Bytes b;
  for (std::size_t i = 0; i < count; ++i) {
    b.push_back(static_cast<std::uint8_t>(i * 37 + i / 251 + seed));
  }
  return b;
}

void put(Bytes& to, std::size_t at, const Bytes& what) {
  REQUIRE(at + what.size() <= to.size());
  std::ranges::copy(what, to.begin() + static_cast<std::ptrdiff_t>(at));
}
void put(Bytes& to, std::size_t at, std::string_view what) { put(to, at, Bytes(what.begin(), what.end())); }
void put32(Bytes& to, std::size_t at, std::uint32_t value) {
  put(to, at,
      Bytes{static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8),
            static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 24)});
}

media::Medium open(const Bytes& image, const std::string& name, std::string_view format) {
  auto medium = media::open_medium(image, name);
  REQUIRE(medium.format() != nullptr);
  CHECK(medium.format()->id == format);
  return medium;
}

Bytes sectors_of(const media::Medium& medium) {
  REQUIRE(medium.sectors != nullptr);
  return medium.sectors->bytes(0, static_cast<std::size_t>(medium.sectors->size()));
}

const media::FilingSystem& files_of(const media::Medium& medium) {
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files != nullptr);
  return *medium.volumes[0].files;
}

} // namespace

TEST_CASE("Media: a disk of plain sectors is laid out by its name and its size", "[media][disk]") {
  struct Case {
    std::string name;
    std::string_view format;
    std::size_t size;
    int cylinders, sides, sectors, sector_size, first;
  };
  for (const auto& c : std::initializer_list<Case>{
           {"a.ss80", "microbeedisk", 409600, 80, 1, 10, 512, 1},
           {"a.ds40", "microbeedisk", 409600, 40, 2, 10, 512, 1},
           {"a.ds80", "microbeedisk", 819200, 80, 2, 10, 512, 1},
           {"a.he2", "hectordisk", 204800, 40, 1, 10, 512, 0},
           {"a.he7", "hectordisk", 737280, 80, 2, 9, 512, 0},
           {"a.he8", "hectordisk", 819200, 80, 2, 10, 512, 0},
           {"a.hmd", "hectordisk", 645120, 70, 2, 9, 512, 1},
           {"a.mfloppy", "mtxdisk", 655360, 80, 2, 16, 256, 1},
           {"a.mfl", "mtxdisk", 327680, 40, 2, 16, 256, 1},
           {"a.2d", "x12d", 327680, 40, 2, 16, 256, 1},
           {"a.odi", "odi", 829440, 81, 2, 5, 1024, 1},
       }) {
    INFO(c.name);
    const auto image = numbers(c.size);
    const auto medium = open(image, c.name, c.format);
    CHECK(sectors_of(medium) == image);
    REQUIRE(medium.layout.has_value());
    CHECK(medium.layout->cylinders == c.cylinders);
    CHECK(medium.layout->sides == c.sides);
    CHECK(medium.layout->sectors == c.sectors);
    CHECK(medium.layout->sector_size == c.sector_size);
    CHECK(medium.layout->first_sector == c.first);
  }
  CHECK_FALSE(open(numbers(1000), "short.2d", "x12d").problem.empty());
  CHECK(sectors_of(open(numbers(262144), "tape.ddp", "ddp")).size() == 262144);
}

TEST_CASE("Media: the portable CP/M machines' disks are told by their directories", "[media][disk]") {
  for (const auto& format : devices::cpm_disk_formats()) {
    INFO(format.id);
    if (format.hc_basic) {
      continue; // its files aren't CP/M's: below
    }
    const auto program = numbers(40'064); // more than one directory entry holds
    const auto disk = devices::cpm_disk_with_file(format, "game.com", program);
    auto image = devices::cpm_sectors_from_flux(disk, format);
    REQUIRE(image.has_value());
    // what the machine doesn't use of the directory's blocks may hold anything
    const auto start = devices::cpm_data_start(format);
    for (std::size_t at = format.entries * 32; at < std::size_t{format.directory_blocks} * format.block; ++at) {
      (*image)[start + at] = static_cast<std::uint8_t>(at * 7);
    }

    if (format.id == "robotron-800") {
      continue; // it has no plain images: small_dos_tests has a dump of one
    }
    if (format.id == "xerox-820" || format.id == "ibm-3740" || format.id == "osborne-vixen" ||
        format.machines == "v1050" || format.machines == "ampro") {
      continue; // sector for sector the Tiki's 90K disk, the IQ 151's, and the Tiki's of 200K to 800K: taken for those
    }
    // some machines' images have no ending of their own
    const bool plain = format.machines == "tiki100" || format.machines == "rm380z" ||
                       format.machines == "alphatronic" || format.machines == "hc" || format.machines == "hc cobra" ||
                       format.id == "nascom-ds";
    const std::string kind = format.id == "iq151"       ? "iqd"
                             : format.id == "juku"      ? "juk"
                             : format.id == "profi"     ? "profi"
                             : format.id == "nascom-ss" ? "nascomcpm"
                             : plain                    ? "sectors"
                                                        : "cpmdisk";
    const std::string name = kind == "cpmdisk"     ? "a.cpm"
                             : kind == "profi"     ? "a.pro"
                             : format.machines == "nascom" ? "a.dsk"
                             : plain               ? "a.img"
                                                   : "a." + kind;
    const auto medium = open(*image, name, kind);
    const auto& files = files_of(medium);
    CHECK(files.name() == "CP/M (" + std::string(format.name) + ")");
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "GAME.COM");
    CHECK((files.read(list[0]).bytes == program)); // not expanded: 40,000 bytes are too many for the report

    // a file put on it goes to the right sectors
    media::ImageEdit edit(medium);
    const auto letter = numbers(5'120, 9);
    edit.add(0, "", {"letter.txt", letter, {}, {}});
    const auto changed = edit.image();
    CHECK(changed.size() == image->size());
    const auto again = open(changed, name, kind);
    const auto both = files_of(again).list();
    REQUIRE(both.size() == 2);
    CHECK((files_of(again).read(both[0]).bytes == program));
    CHECK((files_of(again).read(both[1]).bytes == letter));

    if (!format.fm && !format.boot_fm) { // an Extended DSK has every sector's own number and size
      const auto saved = devices::write_disk_image(disk, "a.dsk", "dsk");
      REQUIRE(saved.has_value());
      const auto recorded = media::open_medium(saved->image, "a." + saved->extension);
      const auto same = files_of(recorded).list();
      REQUIRE(same.size() == 1);
      CHECK((files_of(recorded).read(same[0]).bytes == program));
      CHECK(recorded.problem.empty());
    }
  }
}

TEST_CASE("Media: an HC's BASIC disks list their files as BASIC names them", "[media][disk]") {
  int disks = 0;
  for (const auto& format : devices::cpm_disk_formats()) {
    if (!format.hc_basic) {
      continue;
    }
    INFO(format.id);
    ++disks;
    // the Interface 1's header: a program of 300 bytes that starts at line 10
    auto program = numbers(309);
    put(program, 0, Bytes{0, 0x2C, 0x01, 0xCB, 0x5C, 0x2C, 0x01, 0x0A, 0x00});
    const auto image = devices::cpm_sectors_from_flux(devices::cpm_disk_with_file(format, "three.wee", program), format);
    REQUIRE(image.has_value());
    const auto medium = open(*image, "a.img", "sectors");
    const auto& files = files_of(medium);
    CHECK(files.name() == format.name);
    CHECK_FALSE(files.can_change());
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].name == "THREE   WEE"); // eleven characters, no full stop
    CHECK(list[0].kind == "BASIC LINE 10");
    CHECK(list[0].size == program.size());
    CHECK(files.read(list[0]).bytes == program);
  }
  CHECK(disks == 2);
}

TEST_CASE("Media: a Colour Genie's CGD gives its sectors", "[media][disk]") {
  constexpr std::size_t kHeading = 80 + 4 * 256, kSectors = 40 * 18 * 256;
  Bytes image(kHeading + kSectors);
  put32(image, 0, 40);
  put32(image, 4, 1);
  put32(image, 8, 18);
  put32(image, 12, 256);
  const auto body = numbers(kSectors);
  put(image, kHeading, body);
  CHECK(sectors_of(open(image, "genie.cgd", "cgd")) == body);
}

TEST_CASE("Media: a VTech disk gives its sectors, and says which are missing", "[media][disk]") {
  constexpr std::size_t kSize = devices::kVtechSectorBytes;
  Bytes image, body;
  for (int track = 0; track < devices::kVtechTracks; ++track) {
    for (int sector = 0; sector < devices::kVtechSectors; ++sector) {
      const auto data = numbers(kSize, static_cast<unsigned>(track * 16 + sector));
      body.insert(body.end(), data.begin(), data.end());
      const auto t = static_cast<std::uint8_t>(track), s = static_cast<std::uint8_t>(sector);
      for (const auto& part : {Bytes(6, 0x80), Bytes{0, 0xFE, 0xE7, 0x18, 0xC3, t, s, static_cast<std::uint8_t>(t + s)},
                               Bytes(5, 0x80), Bytes{0, 0xC3, 0x18, 0xE7, 0xFE}, data, Bytes(2)}) {
        image.insert(image.end(), part.begin(), part.end());
      }
    }
  }
  REQUIRE(image.size() == 98560); // as the real ones are
  const auto whole = open(image, "vz.dsk", "vtechdsk");
  CHECK(sectors_of(whole) == body);
  CHECK(whole.problem.empty());

  image.resize(image.size() / 2);
  const auto half = open(image, "vz.dsk", "vtechdsk");
  CHECK(half.sectors->size() == body.size());
  CHECK_FALSE(half.problem.empty());
}

TEST_CASE("Media: a Sorcerer's disk gives its sectors", "[media][disk]") {
  Bytes image, body;
  for (int track = 0; track < 77; ++track) {
    for (int sector = 0; sector < 16; ++sector) {
      const auto data = numbers(256, static_cast<unsigned>(track * 16 + sector));
      const auto record = devices::sorcerer_sector_record(track, sector, data);
      image.insert(image.end(), record.begin(), record.end());
      body.insert(body.end(), data.begin(), data.end());
    }
  }
  CHECK(sectors_of(open(image, "cpm.dsk", "sorcererdsk")) == body);
}

TEST_CASE("Media: a Macintosh's MOOF gives its sectors", "[media][disk]") {
  const auto body = numbers(409600);
  const auto moof = devices::write_moof(devices::load_mac_disk(body).disk);
  const auto medium = open(moof, "system.moof", "moof");
  CHECK(sectors_of(medium) == body);
  CHECK(medium.problem.empty());
}

TEST_CASE("Media: a MOOF of a 1.44 MB disk gives its sectors", "[media][disk]") {
  const auto body = numbers(1474560);
  const auto moof = devices::write_moof(devices::load_mac_disk(body, true).disk);
  const auto medium = open(moof, "system.moof", "moof");
  CHECK(sectors_of(medium) == body);
  CHECK(medium.problem.empty());
}

TEST_CASE("Media: an A2R is a Macintosh's if its disk is of 3.5 inches", "[media][disk]") {
  Bytes head(100);
  put(head, 0, "A2R3");
  put(head, 8, "INFO");
  const auto first = [&] {
    const auto matches = media::identify(head, head.size(), "game.a2r");
    return matches.empty() ? std::string() : std::string(matches.front().format->id);
  };
  head[49] = 1; // the drive: a 5.25-inch one
  CHECK(first() == "apple2a2r");
  head[49] = 2;
  CHECK(first() == "a2r");
}

TEST_CASE("Media: a LaserDisc shows its sides and its digital tracks", "[media][disk]") {
  const auto medium =
      media::open_medium_file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/megadrive/laserdisc.mmi");
  REQUIRE(medium.format() != nullptr);
  CHECK(medium.format()->id == "mmi");
  CHECK(medium.problem.empty());
  REQUIRE(medium.disc != nullptr);
  CHECK(medium.disc->tracks().size() == 2);
  REQUIRE(medium.facts.size() == 3);
  CHECK(medium.facts[0].value == "MegaLD");
  CHECK(medium.facts[2].value == "150 pictures, no digital tracks");
}

TEST_CASE("Media: a Deep Thought disk gives its files", "[media][disk]") {
  constexpr std::size_t kBlock = 2048;
  auto image = devices::blank_dti();
  const auto block = [](const Bytes& bytes) {
    Bytes out(8, 0xFF);
    out.push_back(0x2A);
    out.insert(out.end(), bytes.begin(), bytes.end());
    return out;
  };
  const auto body = numbers(3000), words = numbers(100, 9);
  Bytes catalogue{40, 0, 8}; // 40 tracks of 2,048 bytes
  Bytes used(38);
  used[0] = 1; // tracks 2 and 4 are the first file's, 3 the second's
  used[1] = 2;
  used[2] = 1;
  catalogue.insert(catalogue.end(), used.begin(), used.end());
  for (const auto& entry : {Bytes{4, 'G', 'A', 'M', 'E', 0xB8, 0x0B, 0x00, 0x40}, Bytes{2, 'h', 'i', 100, 0, 0, 0}}) {
    catalogue.insert(catalogue.end(), entry.begin(), entry.end());
  }
  catalogue.push_back(0);
  image.find(0, 0)->data = block(catalogue);
  auto first = Bytes(body.begin(), body.begin() + kBlock), last = Bytes(body.begin() + kBlock, body.end()),
       small = words;
  last.resize(kBlock);
  small.resize(kBlock);
  image.find(2, 0)->data = block(first);
  image.find(4, 0)->data = block(last);
  image.find(3, 0)->data = block(small);

  const auto medium = open(devices::write_dti(image), "ace.dti", "dti");
  const auto& files = files_of(medium);
  const auto list = files.list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "GAME");
  CHECK(list[0].kind == "bytes &4000");
  CHECK(files.read(list[0]).bytes == body);
  CHECK(files.read(list[0]).problem.empty());
  CHECK(list[1].name == "hi");
  CHECK(list[1].kind == "dictionary");
  CHECK(files.read(list[1]).bytes == words);
}

TEST_CASE("Media: a Compucolor's disk gives its files", "[media][disk][ccvf]") {
  devices::CcvfDisk disk;
  std::size_t bit = 0; // where on the disk
  const auto send = [&](const Bytes& characters) {
    for (const int character : characters) {
      const int bits = (character << 1) | 0x200; // the start bit first, the stop bit last
      for (int index = 0; index < 10; ++index, ++bit) {
        if (((bits >> index) & 1) == 0) {
          disk.levels[bit / 8] &= static_cast<std::uint8_t>(~(1 << (bit % 8)));
        }
      }
    }
  };
  const auto checked = [](Bytes characters) {
    auto crc = devices::crc16::kInit;
    for (const auto character : characters) {
      crc = devices::crc16::update(crc, character);
    }
    characters.push_back(static_cast<std::uint8_t>(crc >> 8));
    characters.push_back(static_cast<std::uint8_t>(crc));
    return characters;
  };
  const auto write = [&](std::size_t block, Bytes data) {
    const auto track = static_cast<std::uint8_t>(1 + block / 10);
    const auto sector = static_cast<std::uint8_t>(block % 10);
    // out of order and not on a byte's edge, as FCS has them
    bit = track * devices::kCcvfTrackBits + 101 + std::size_t{1506} * ((sector * 7u) % 10);
    data.resize(devices::kFcsSectorBytes);
    data.insert(data.begin(), 0x5A);
    send(checked({0x55, track, sector}));
    send({0xFF, 0xFF, 0xFF});
    send(checked(data));
  };
  const auto body = numbers(200);
  Bytes directory{0, 0, 0x41};
  const auto text = [&](std::string_view characters) {
    directory.insert(directory.end(), characters.begin(), characters.end());
  };
  text("GAMES     ");
  directory.resize(2 + 21);
  directory.push_back(3);
  text("MENU  BAS");
  for (const int byte : {2, 9, 0, 2, 0, 72, 0x9A, 0x82, 0, 0, 0, 1}) { // blocks 9 and 10; then the free space
    directory.push_back(static_cast<std::uint8_t>(byte));
  }
  write(0, directory);
  write(9, Bytes(body.begin(), body.begin() + 128));
  write(10, Bytes(body.begin() + 128, body.end()));

  const auto medium = open(devices::write_ccvf(disk), "games.ccvf", "ccvf");
  const auto& files = files_of(medium);
  CHECK(files.name() == "GAMES");
  const auto list = files.list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].name == "MENU.BAS;2");
  CHECK(list[0].kind == "loads at &829A");
  CHECK(files.read(list[0]).bytes == body);
  CHECK(files.read(list[0]).problem.empty());
}

TEST_CASE("Media: a Larken disk gives its files", "[media][disk]") {
  constexpr std::size_t kTrack = devices::kLarkenTrackBytes, kHeading = 24, kInTrack = kTrack - kHeading;
  auto image = devices::blank_larken_image();
  const auto body = numbers(kInTrack + 500);
  Bytes cell(36);
  put(cell, 0, Bytes{0xFF, 0x2C, 0x26, 0x32, 0x2A, 0, 0, 0, 0, 0, 0xFD, 0x83, 0x85, 0xF9}); // "GAME", on tracks 3 and 5
  put(image, kHeading + 80, cell);
  const auto track = [&](std::size_t number, const Bytes& bytes) {
    put(image, number * kTrack, Bytes{0xFF, static_cast<std::uint8_t>(number)});
    put(image, number * kTrack + 14,
        Bytes{static_cast<std::uint8_t>(bytes.size()), static_cast<std::uint8_t>(bytes.size() >> 8)});
    put(image, number * kTrack + kHeading, bytes);
  };
  track(3, Bytes(body.begin(), body.begin() + kInTrack));
  track(5, Bytes(body.begin() + kInTrack, body.end()));

  const auto medium = open(image, "zx81.lark", "lark");
  const auto& files = files_of(medium);
  REQUIRE(files.list().size() == 1);
  CHECK(files.list()[0].name == "GAME");
  CHECK(files.read(files.list()[0]).bytes == body);
}

TEST_CASE("Media: a Heathkit's HDOS disk gives its files", "[media][disk]") {
  constexpr std::size_t kSector = 256;
  Bytes image(400 * kSector);
  put(image, 9 * kSector, Bytes{1, 0, 0, 100, 0, 110, 0, 2}); // the directory, the table, sectors to a group
  put(image, 9 * kSector + 0x11, Bytes{'G', 'A', 'M', 'E', 'S', ' ', ' '});
  put(image, 110 * kSector + 20, Bytes{30, 0}); // group 20 goes on in 30
  put(image, 110 * kSector + 30, Bytes{0});
  Bytes directory(2 * kSector, 0xFF);
  put(directory, 0, Bytes{'P', 'L', 'A', 'Y', 0, 0, 0, 0, 'A', 'B', 'S', 0, 0, 0, 0x20, 0, 20, 30, 1, 0x63,
                          0x15, 0x63, 0x15});
  put(directory, 506, Bytes{0, 23, 100, 0, 0, 0});
  put(image, 100 * kSector, directory);
  const auto body = numbers(3 * kSector);
  put(image, 40 * kSector, Bytes(body.begin(), body.begin() + 2 * kSector));
  put(image, 60 * kSector, Bytes(body.begin() + 2 * kSector, body.end()));

  const auto medium = open(image, "games.h8d", "h8d");
  const auto& files = files_of(medium);
  REQUIRE(files.list().size() == 1);
  CHECK(files.label() == "GAMES");
  CHECK(files.list()[0].name == "PLAY.ABS");
  CHECK(files.list()[0].date == "1980-11-03");
  CHECK(files.list()[0].attributes == "read-only");
  CHECK(files.read(files.list()[0]).bytes == body);
}

TEST_CASE("Media: an IMSAI's CP/M disk gives its files", "[media][disk]") {
  constexpr std::size_t kSector = 128;
  constexpr std::size_t kTrack = 26 * kSector;
  Bytes image(77 * kTrack, 0xE5);
  // one record more than a block, in blocks 2 and 3
  put(image, 2 * kTrack, Bytes{0, 'P', 'L', 'A', 'Y', ' ', ' ', ' ', ' ', 'C', 'O', 'M', 0, 0, 0, 9, 2, 3, 0, 0,
                               0, 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0});
  const auto body = numbers(9 * kSector);
  // records 16 to 24 of the track, by CP/M's usual table of places
  const std::array<std::size_t, 9> places = {19, 25, 5, 11, 17, 23, 3, 9, 15};
  for (std::size_t record = 0; record < places.size(); ++record) {
    const auto from = body.begin() + static_cast<std::ptrdiff_t>(record * kSector);
    put(image, 2 * kTrack + places[record] * kSector, Bytes(from, from + kSector));
  }

  const auto medium = open(image, "cpm.dsk", "imsaidsk");
  const auto& files = files_of(medium);
  REQUIRE(files.list().size() == 1);
  CHECK(files.list()[0].name == "PLAY.COM");
  CHECK_FALSE(files.can_change());
  CHECK(files.read(files.list()[0]).bytes == body);
}

TEST_CASE("Media: a Sharp MZ's Quick Disk gives its files", "[media][disk]") {
  const auto body = numbers(700);
  Bytes image;
  const auto block = [&](std::initializer_list<Bytes> parts) {
    image.insert(image.end(), {0, 0x16, 0x16, 0xA5});
    for (const auto& part : parts) {
      image.insert(image.end(), part.begin(), part.end());
    }
    image.insert(image.end(), {'C', 'R', 'C'});
  };
  Bytes heading(64);
  put(heading, 0, Bytes{1, 'G', 'A', 'M', 'E', 0x0D});
  put(heading, 20, Bytes{0xBC, 2, 0, 0x12, 0x10, 0x12}); // 700 bytes at 1200h, entry 1210h
  block({Bytes{2}});
  block({Bytes{0, 64, 0}, heading});
  block({Bytes{5, 0xBC, 2}, body});

  const auto recorded = devices::read_quick_disk(image, "mzq");
  REQUIRE(recorded.has_value());
  const auto check = [&](const Bytes& file, const std::string& name) {
    const auto medium = open(file, name, "quickdisk");
    const auto& files = files_of(medium);
    REQUIRE(files.list().size() == 1);
    CHECK(files.list()[0].name == "GAME");
    CHECK(files.list()[0].kind == "code &1200, entry &1210");
    CHECK(files.read(files.list()[0]).bytes == body);
    return files.read(files.list()[0]).problem;
  };
  CHECK(check(image, "game.mzq").empty());
  CHECK(check(devices::write_quick_disk(*recorded), "game.qdf").empty());

  CHECK_FALSE(open(devices::write_quick_disk(devices::blank_quick_disk()), "blank.qd", "quickdisk").problem.empty());
}

TEST_CASE("Media: the PC-98's hard disks are read past their headings", "[media][disk]") {
  constexpr std::size_t kSectors = 2 * 8 * 33;
  const auto disk = [](std::size_t heading, std::size_t sector) {
    Bytes image(heading + 4 * 8 * 33 * sector);
    put(image, heading + 4, "IPL1");
    put(image, heading + sector, Bytes{0xA0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 3, 0}); // cylinders 2 to 3
    put(image, heading + sector + 16, "MS-DOS");
    return image;
  };
  const auto check = [&](const Bytes& image, const std::string& name, std::string_view format, std::size_t sector) {
    const auto medium = open(image, name, format);
    REQUIRE(medium.volumes.size() == 1);
    CHECK(medium.volumes[0].name == "MS-DOS");
    CHECK(medium.volumes[0].offset == kSectors * sector);
    CHECK(medium.volumes[0].size == kSectors * sector);
  };
  auto virtual98 = disk(0xDC, 512);
  put(virtual98, 0, "VHD1.00");
  put(virtual98, 0x8E, Bytes{0, 2, 33, 8, 4, 0});
  check(virtual98, "a.hdd", "vhd98", 512);

  auto slh = disk(512, 512);
  put(slh, 0, "HDIM");
  put32(slh, 0x0C, 512);
  put32(slh, 0x10, 4);
  put32(slh, 0x14, 8);
  put32(slh, 0x18, 33);
  check(slh, "a.slh", "slh", 512);

  auto thd = disk(256, 256);
  put(thd, 0, Bytes{4, 0});
  check(thd, "a.thd", "thd", 256);
}

} // namespace vitrine

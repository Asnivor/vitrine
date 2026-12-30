// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/pc/fat12_disk.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <new>
#include <span>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

TEST_CASE("Plain PC diskette images of every size go to tracks and back", "[floppy][pc]") {
  struct Size {
    std::size_t kilobytes;
    int cylinders;
    int heads;
    int sectors;
  };
  for (const Size size : {Size{160, 40, 1, 8}, Size{180, 40, 1, 9}, Size{200, 40, 1, 10}, Size{320, 40, 2, 8},
                          Size{360, 40, 2, 9}, Size{720, 80, 2, 9}, Size{1200, 80, 2, 15}, Size{1440, 80, 2, 18}}) {
    CAPTURE(size.kilobytes);
    std::vector<std::uint8_t> image(size.kilobytes * 1024);
    for (std::size_t i = 0; i < image.size(); ++i) {
      image[i] = static_cast<std::uint8_t>(i * 7 + i / 512);
    }
    const auto geometry = pc_disk_geometry(image);
    REQUIRE(geometry.has_value());
    CHECK(geometry->cylinders == size.cylinders);
    CHECK(geometry->heads == size.heads);
    CHECK(geometry->sectors_per_track == size.sectors);
    const PcDisk disk = load_pc_disk(image);
    REQUIRE(disk.geometry.has_value());
    CHECK(pc_sectors_from_flux(disk.disk, *disk.geometry) == image);
  }
}

TEST_CASE("An FLP is plain sectors after its header", "[floppy][pc]") {
  std::vector<std::uint8_t> sectors(737280);
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    sectors[i] = static_cast<std::uint8_t>(i * 5 + i / 512);
  }
  std::vector<std::uint8_t> image{'P', 'C', 'M', 0, 0, 2, 0, 80, 0, 9, 0, 0, 2};
  image.insert(image.end(), sectors.begin(), sectors.end());
  CHECK(is_pcm_flp(image, image.size()));
  CHECK_FALSE(is_pcm_flp(image, image.size() - 1));
  CHECK_FALSE(is_pcm_flp(sectors, sectors.size()));
  const PcDisk disk = load_pc_disk(image);
  REQUIRE(disk.geometry.has_value());
  CHECK(pc_sectors_from_flux(disk.disk, *disk.geometry) == sectors);
}

TEST_CASE("An IMD's tracks keep their sectors' numbers and data", "[floppy][pc]") {
  std::vector<std::uint8_t> image;
  for (const char letter : std::string("IMD 1.18: 01/01/2026 00:00:00\r\nTest\x1A")) {
    image.push_back(static_cast<std::uint8_t>(letter));
  }
  // 250 kbit/s MFM, cylinder 0, head 0, nine sectors of 512 bytes, each one byte repeated.
  for (const int value : {5, 0, 0, 9, 2, 1, 2, 3, 4, 5, 6, 7, 8, 9}) {
    image.push_back(static_cast<std::uint8_t>(value));
  }
  for (int sector = 1; sector <= 9; ++sector) {
    image.push_back(2);
    image.push_back(static_cast<std::uint8_t>(0x10 * sector));
  }
  const PcDisk loaded = load_pc_disk(image);
  CHECK(loaded.extension == "imd");
  const FluxDisk& disk = loaded.disk;
  DiskGeometry geometry = *pc_disk_geometry(std::vector<std::uint8_t>(368640));
  const auto sectors = pc_sectors_from_flux(disk, geometry);
  for (std::size_t sector = 0; sector < 9; ++sector) {
    CHECK(sectors[sector * 512] == 0x10 * (sector + 1));
    CHECK(sectors[sector * 512 + 511] == 0x10 * (sector + 1));
  }
}

} // namespace vitrine::devices

TEST_CASE("A 720K MS-DOS disk is made from files", "[pcformats][fat12]") {
  using namespace vitrine::devices;
  CHECK(fat12_name("Zorro (1986)(US Gold).com") == "ZORRO.COM");
  CHECK(fat12_name("start") == "START");
  CHECK(fat12_name("(1986).bas") == "(1986).BAS");

  const std::vector<std::uint8_t> first(1500, 0x11);
  const std::vector<std::uint8_t> second(1, 0x22);
  const std::vector<Fat12File> files{{"one.com", first}, {"two", second}};
  const auto disk = make_fat12_720k(files);
  REQUIRE(disk);
  CHECK(disk->size() == 737'280);
  const auto geometry = pc_disk_geometry(*disk);
  REQUIRE(geometry);
  CHECK(geometry->cylinders == 80);
  const std::string root(disk->begin() + 0xE00, disk->begin() + 0xE00 + 43);
  CHECK(root.starts_with("ONE     COM "));
  CHECK(root.substr(32) == "TWO        ");
  // the media byte, then 2 leads to 3, the first file's last, and 4 is the second's only one
  const std::vector<std::uint8_t> table(disk->begin() + 0x200, disk->begin() + 0x208);
  CHECK(table == std::vector<std::uint8_t>{0xF9, 0xFF, 0xFF, 0x03, 0xF0, 0xFF, 0xFF, 0x0F});
  CHECK((*disk)[0x1C00 + 1499] == 0x11);
  CHECK((*disk)[0x1C00 + 2048] == 0x22);

  const std::vector<std::uint8_t> large(720 * 1024);
  CHECK_FALSE(make_fat12_720k(std::vector<Fat12File>{{"large", large}}));
  CHECK_FALSE(make_fat12_720k(std::vector<Fat12File>{{"same", first}, {"SAME", second}}));
}

namespace vitrine::devices {
namespace {

void check_pc_read(std::span<const std::uint8_t> image) {
  try {
    (void)load_pc_disk(image);
  } catch (const DiskFormatError&) {
  } catch (const std::bad_alloc&) {
    FAIL("PC disk damage allocated without limit");
  } catch (const std::length_error&) {
    FAIL("PC disk damage threw std::length_error");
  } catch (const std::out_of_range&) {
    FAIL("PC disk damage threw std::out_of_range");
  } catch (const std::runtime_error&) {
    FAIL("PC disk damage threw a runtime exception other than DiskFormatError");
  } catch (...) {
    FAIL("PC disk damage threw an unrecognised exception");
  }
}

} // namespace

TEST_CASE("A cut PC disk is refused or gives a usable result", "[floppy][pc][damage]") {
  std::vector<std::uint8_t> sectors(737'280);
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    sectors[i] = static_cast<std::uint8_t>(i * 5 + i / 512);
  }
  std::vector<std::uint8_t> flp{'P', 'C', 'M', 0, 0, 2, 0, 80, 0, 9, 0, 2, 0};
  flp.insert(flp.end(), sectors.begin(), sectors.end());

  for (std::size_t length = 0; length <= 300; ++length) {
    CAPTURE(length);
    check_pc_read(std::span<const std::uint8_t>(flp.data(), length));
  }
  for (const std::size_t length : {5u, 8u, 11u, 12u}) {
    CAPTURE(length);
    check_pc_read(std::span<const std::uint8_t>(flp.data(), length));
  }
  CHECK_FALSE(is_pcm_flp(flp, 8));
  CHECK_FALSE(is_pcm_flp({}, 0));
}

TEST_CASE("PC FLP dimensions use only bounded usable values", "[floppy][pc][damage]") {
  for (const std::uint16_t sides : {std::uint16_t{0}, std::uint16_t{0xFFFF}}) {
    for (const std::uint16_t tracks : {std::uint16_t{0}, std::uint16_t{0xFFFF}}) {
      for (const std::uint16_t sectors : {std::uint16_t{0}, std::uint16_t{0xFFFF}}) {
        for (const std::uint16_t sector_size : {std::uint16_t{0}, std::uint16_t{0xFFFF}}) {
          std::vector<std::uint8_t> image{'P', 'C', 'M', 0, 0};
          for (const std::uint16_t value : {sides, tracks, sectors, sector_size}) {
            image.push_back(static_cast<std::uint8_t>(value));
            image.push_back(static_cast<std::uint8_t>(value >> 8));
          }
          CHECK_FALSE(is_pcm_flp(image, image.size()));
          check_pc_read(image);
        }
      }
    }
  }
}

TEST_CASE("PC parameter block counts are bounded", "[floppy][pc][damage]") {
  std::vector<std::uint8_t> image(737'280, 0);
  for (const std::size_t at : {0x0Bu, 0x13u, 0x18u, 0x1Au}) {
    for (const std::uint16_t value : {std::uint16_t{0}, std::uint16_t{0xFFFF}}) {
      image[at] = static_cast<std::uint8_t>(value);
      image[at + 1] = static_cast<std::uint8_t>(value >> 8);
      (void)pc_disk_geometry(image);
      check_pc_read(image);
    }
  }
}

TEST_CASE("Empty, all zero and all FF PC images remain contained", "[floppy][pc][damage]") {
  check_pc_read({});
  for (const std::uint8_t value : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(737'280, value);
    (void)pc_disk_geometry(image);
    check_pc_read(image);
  }
  CHECK_FALSE(is_pcm_flp(std::vector<std::uint8_t>(300, 0xFF), 300));
}

TEST_CASE("FAT12 hostile file counts and sizes give no host-sized allocation", "[floppy][pc][damage]") {
  std::vector<Fat12File> many;
  for (int i = 0; i < 113; ++i) {
    many.push_back({"same", std::vector<std::uint8_t>{}});
  }
  CHECK_FALSE(make_fat12_720k(many));

  const std::vector<std::uint8_t> first(1500, 0x11);
  const std::vector<std::uint8_t> second(1, 0x22);
  CHECK_FALSE(make_fat12_720k(std::vector<Fat12File>{{"same", first}, {"SAME", second}}));
  CHECK_FALSE(make_fat12_720k(std::vector<Fat12File>{{"large", std::vector<std::uint8_t>(720 * 1024)}}));
  CHECK_FALSE(make_fat12_720k(std::vector<Fat12File>{{"", first}, {"", second}}));
  CHECK(make_fat12_720k(std::vector<Fat12File>{}).has_value());
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/pc/fat12_disk.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"

#include <catch2/catch_test_macros.hpp>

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

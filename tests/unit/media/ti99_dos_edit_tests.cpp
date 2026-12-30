// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kTi99Sectors = 360;

Bytes numbers(std::size_t size, std::uint8_t seed) {
  Bytes bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + seed);
  }
  return bytes;
}

Bytes padded(Bytes bytes, std::size_t size) {
  bytes.resize(size);
  return bytes;
}

media::ImageEdit make_edit() {
  Bytes image = media::make_blank(*media::find_blank("ti99"), {});
  return media::ImageEdit(media::open_medium(std::move(image), "disk.dsk"));
}

Bytes reopened(media::ImageEdit& edit) {
  Bytes image = edit.image();
  const auto medium = media::open_medium(image, "disk.dsk");
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files);
  return image;
}

void check_free(const Bytes& image, std::uint64_t sectors) {
  const auto medium = media::open_medium(image, "disk.dsk");
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files);
  const auto free = medium.volumes[0].files->free_bytes();
  REQUIRE(free);
  // Every TI99 sector has 256 bytes, so the allocation map count is checked in sectors here.
  CHECK(*free == sectors * kSector);
}

void check_file(const Bytes& image, std::string_view name, const Bytes& expected, std::string_view kind) {
  const auto medium = media::open_medium(image, "disk.dsk");
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files);
  const auto file = media::find_file(*medium.volumes[0].files, name);
  REQUIRE(file);
  CHECK(file->kind == kind);
  const auto read = medium.volumes[0].files->read(*file);
  CHECK(read.whole());
  CHECK(read.bytes == expected);
}

void check_directory(const Bytes& image, std::initializer_list<std::uint16_t> descriptors) {
  std::size_t at = 0;
  for (const auto descriptor : descriptors) {
    // 128 pointer slots occupy sector 1 in pairs, big-endian on disk.
    CHECK(image[kSector + at] == static_cast<std::uint8_t>(descriptor >> 8));
    CHECK(image[kSector + at + 1] == static_cast<std::uint8_t>(descriptor & 0xFF));
    at += 2;
  }
  for (; at < kSector; at += 2) {
    CHECK(image[kSector + at] == 0);
    CHECK(image[kSector + at + 1] == 0);
  }
}

void check_descriptor_name(const Bytes& image, std::uint16_t sector, std::string_view name) {
  for (std::size_t i = 0; i < name.size(); ++i) {
    CHECK(image[sector * kSector + i] == static_cast<std::uint8_t>(name[i]));
  }
  for (std::size_t i = name.size(); i < 10; ++i) {
    CHECK(image[sector * kSector + i] == static_cast<std::uint8_t>(' '));
  }
}

} // namespace

TEST_CASE("TI99 DOS blank has the hand-counted geometry and tables", "[media][edit]") {
  Bytes image = media::make_blank(*media::find_blank("ti99"), {});

  // 40 tracks at 9 sectors per track, with one side, give 360 sectors of 256 bytes.
  REQUIRE(image.size() == kTi99Sectors * kSector);
  CHECK(image.size() == 92160);
  CHECK(image[0] == 'B');
  CHECK(image[4] == 'K');
  CHECK(image[10] == 0x01);
  CHECK(image[11] == 0x68);
  CHECK(image[12] == 9);
  CHECK(image[13] == 'D');
  CHECK(image[14] == 'S');
  CHECK(image[15] == 'K');
  CHECK(image[16] == ' ');
  CHECK(image[17] == 40);
  CHECK(image[18] == 1);
  CHECK(image[19] == 1);

  // Sectors zero and one belong to the disk tables, so the map marks their two bits at byte 56.
  CHECK(image[56] == 0x03);
  for (std::size_t i = 57; i <= 100; ++i) {
    CHECK(image[i] == 0);
  }
  for (std::size_t i = 101; i < kSector; ++i) {
    CHECK(image[i] == 0xFF);
  }
  for (std::size_t i = 0; i < kSector; ++i) {
    CHECK(image[kSector + i] == 0);
  }
  check_free(image, 358);
}

TEST_CASE("TI99 DOS names use ten capital letters", "[media][edit]") {
  auto edit = make_edit();
  const std::string name = edit.add(0, "", {"abcdefghijk", {1, 2, 3}, {}, {}});

  CHECK(name == "ABCDEFGHIJ");
  Bytes image = reopened(edit);
  check_free(image, 356);
  check_directory(image, {2});
  check_descriptor_name(image, 2, "ABCDEFGHIJ");
  check_file(image, "ABCDEFGHIJ", Bytes{1, 2, 3}, "PROGRAM");

  // Sector 2 is the descriptor and sector 34 is the first data sector. The other 358 map bits stay at zero.
  CHECK(image[56] == 0x07);
  CHECK(image[60] == 0x04);
  CHECK(image[512 + 12] == 0x01);
  CHECK(image[512 + 14] == 0);
  CHECK(image[512 + 15] == 1);
  CHECK(image[512 + 16] == 3);
  CHECK(image[512 + 28] == 34);
  CHECK(image[512 + 29] == 0);
  CHECK(image[512 + 30] == 0);
  CHECK(image[512 + 31] == 0);

  CHECK(edit.rename(0, "ABCDEFGHIJ", "longername") == "LONGERNAME");
  image = reopened(edit);
  check_directory(image, {2});
  check_descriptor_name(image, 2, "LONGERNAME");
  check_file(image, "LONGERNAME", Bytes{1, 2, 3}, "PROGRAM");
}

TEST_CASE("TI99 DOS rejects a duplicate name and an empty name", "[media][edit]") {
  auto edit = make_edit();
  (void)edit.add(0, "", {"alpha", numbers(300, 1), {}, {}});
  Bytes image = reopened(edit);
  check_free(image, 355);
  check_directory(image, {2});

  CHECK_THROWS(edit.add(0, "", {"ALPHA", numbers(1, 2), {}, {}}));
  CHECK_THROWS(edit.rename(0, "ALPHA", ""));
  image = reopened(edit);
  check_free(image, 355);
  check_directory(image, {2});
  check_file(image, "ALPHA", numbers(300, 1), "PROGRAM");
}

TEST_CASE("TI99 DOS has at most 127 files", "[media][edit]") {
  auto edit = make_edit();
  for (std::size_t i = 0; i < 127; ++i) {
    const std::string name = "F" + std::to_string(i);
    (void)edit.add(0, "", {name, {}, {}, {}});
  }

  Bytes image = reopened(edit);
  // One descriptor sector is used for each file: 127 from sector 2 through sector 128.
  // That leaves 360 - 129 occupied sectors, with sectors zero and one also occupied by the tables.
  check_free(image, 231);
  const auto medium = media::open_medium(image, "disk.dsk");
  REQUIRE(medium.volumes[0].files);
  CHECK(medium.volumes[0].files->list().size() == 127);
  CHECK(image[56] == 0xFF);
  CHECK(image[72] == 0x01);
  for (std::size_t i = 57; i < 72; ++i) {
    CHECK(image[i] == 0xFF);
  }

  CHECK_THROWS(edit.add(0, "", {"EXTRA", {}, {}, {}}));
  image = reopened(edit);
  CHECK(media::open_medium(image, "disk.dsk").volumes[0].files->list().size() == 127);
  check_free(image, 231);
  for (std::size_t i = 0; i < 127; ++i) {
    const std::string name = "F" + std::to_string(i);
    CHECK(media::find_file(*media::open_medium(image, "disk.dsk").volumes[0].files, name));
  }
  CHECK(image[kSector + 254] == 0);
  CHECK(image[kSector + 255] == 0);
}

TEST_CASE("TI99 DOS DIS FIX descriptor uses 256-byte sectors", "[media][edit]") {
  auto edit = make_edit();
  (void)edit.add(0, "", {"fixed", numbers(130, 1), "DIS/FIX 80", {}});

  Bytes image = reopened(edit);
  // 130 bytes round up to one 256-byte sector. DIS/FIX 80 has 256/80 = 3 records per sector.
  check_free(image, 356);
  check_directory(image, {2});
  check_descriptor_name(image, 2, "FIXED");
  CHECK(image[512 + 12] == 0);
  CHECK(image[512 + 13] == 3);
  CHECK(image[512 + 14] == 0);
  CHECK(image[512 + 15] == 1);
  CHECK(image[512 + 16] == 0);
  CHECK(image[512 + 17] == 80);
  CHECK(image[512 + 18] == 3);
  CHECK(image[512 + 19] == 0);
  check_file(image, "FIXED", padded(numbers(130, 1), 256), "DIS/FIX 80");
}

TEST_CASE("TI99 DOS DIS VAR descriptor counts the variable last sector", "[media][edit]") {
  auto edit = make_edit();
  Bytes variable(130);
  variable[0] = 3;
  variable[1] = 0xAA;
  variable[2] = 0xBB;
  variable[3] = 0xCC;
  variable[4] = 0xFF;
  (void)edit.add(0, "", {"variable", variable, "DIS/VAR 80", {}});

  Bytes image = reopened(edit);
  // 255/(80+1) = 3 records per sector. Three-byte record lengths stop at the FF at offset 4.
  check_free(image, 356);
  check_directory(image, {2});
  check_descriptor_name(image, 2, "VARIABLE");
  CHECK(image[512 + 12] == 0x80);
  CHECK(image[512 + 13] == 3);
  CHECK(image[512 + 14] == 0);
  CHECK(image[512 + 15] == 1);
  CHECK(image[512 + 16] == 4);
  CHECK(image[512 + 17] == 80);
  CHECK(image[512 + 18] == 1);
  CHECK(image[512 + 19] == 0);
  check_file(image, "VARIABLE", padded(variable, 256), "DIS/VAR 80");
}

TEST_CASE("TI99 DOS deletes data and descriptors and restores free sectors", "[media][edit]") {
  auto edit = make_edit();
  (void)edit.add(0, "", {"one", numbers(256, 1), {}, {}});
  (void)edit.add(0, "", {"two", numbers(256, 2), {}, {}});
  Bytes image = reopened(edit);
  check_free(image, 354);

  edit.remove(0, "ONE");
  image = reopened(edit);
  check_free(image, 356);
  check_directory(image, {3});
  check_file(image, "TWO", numbers(256, 2), "PROGRAM");

  edit.remove(0, "TWO");
  image = reopened(edit);
  // The directory and allocation table return to the blank state; both no-longer-used descriptors and data go free.
  check_free(image, 358);
  check_directory(image, {});
  CHECK(image[56] == 0x03);
  CHECK(image[60] == 0);
  CHECK(media::open_medium(image, "disk.dsk").volumes[0].files->list().empty());
}

TEST_CASE("TI99 DOS renaming updates one descriptor and sorts it again", "[media][edit]") {
  auto edit = make_edit();
  (void)edit.add(0, "", {"zulu", numbers(256, 1), {}, {}});
  (void)edit.add(0, "", {"bravo", numbers(256, 2), {}, {}});

  CHECK(edit.rename(0, "ZULU", "alpha") == "ALPHA");
  Bytes image = reopened(edit);
  // ALPHA now sorts ahead of BRAVO, while ZULU's descriptor sector remains 2.
  check_free(image, 354);
  check_directory(image, {2, 3});
  check_descriptor_name(image, 2, "ALPHA");
  check_descriptor_name(image, 3, "BRAVO");
  check_file(image, "ALPHA", numbers(256, 1), "PROGRAM");
  check_file(image, "BRAVO", numbers(256, 2), "PROGRAM");
}

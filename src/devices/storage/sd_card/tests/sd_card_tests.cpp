// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/sd_card/fat32_card.h"
#include "devices/storage/sd_card/fat32_files.h"
#include "devices/storage/sd_card/sd_card.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using vitrine::devices::CardFile;
using vitrine::devices::DiskImage;
using vitrine::devices::make_fat32_card;
using vitrine::devices::read_fat32_file;
using vitrine::devices::SdCard;
using vitrine::emu::StateArchive;

constexpr std::size_t kSectors = 2048;

std::vector<std::uint8_t> numbered_sectors() {
  std::vector<std::uint8_t> bytes(kSectors * DiskImage::kSectorBytes);
  for (std::size_t sector = 0; sector < kSectors; ++sector) {
    bytes[sector * DiskImage::kSectorBytes] = static_cast<std::uint8_t>(sector);
  }
  return bytes;
}

// The first byte of the answer that isn't FF.
int next_byte(SdCard& card) {
  constexpr int kPatience = 16;
  for (int index = 0; index < kPatience; ++index) {
    const int byte = card.exchange(0xFF);
    if (byte != 0xFF) {
      return byte;
    }
  }
  return 0xFF;
}

int command(SdCard& card, int number, std::uint32_t argument = 0) {
  static_cast<void>(card.exchange(static_cast<std::uint8_t>(0x40 | number)));
  for (int shift = 24; shift >= 0; shift -= 8) {
    static_cast<void>(card.exchange(static_cast<std::uint8_t>(argument >> shift)));
  }
  static_cast<void>(card.exchange(0x01));
  return next_byte(card);
}

void skip(SdCard& card, int count) {
  for (int index = 0; index < count; ++index) {
    static_cast<void>(card.exchange(0xFF));
  }
}

void start(SdCard& card) {
  card.select(true);
  CHECK(command(card, 0) == 0x01);
  CHECK(command(card, 8, 0x1AA) == 0x01);
  skip(card, 3);
  CHECK(card.exchange(0xFF) == 0xAA);
  CHECK(command(card, 55) == 0x01);
  CHECK(command(card, 41, 0x40000000) == 0x00);
  CHECK(command(card, 58) == 0x00);
  CHECK(card.exchange(0xFF) == 0xC0);
  skip(card, 3);
}

} // namespace

TEST_CASE("SD card: it starts up, and reads, writes and streams blocks", "[x16]") {
  const auto image = DiskImage::open(numbered_sectors());
  SdCard card;
  card.select(true);
  CHECK(card.exchange(0x40) == 0xFF); // an empty socket
  card.insert(image);
  start(card);

  CHECK(command(card, 17, 5) == 0x00);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 5);
  skip(card, 513);
  CHECK(card.exchange(0xFF) == 0xFF);

  CHECK(command(card, 18, 7) == 0x00);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 7);
  skip(card, 513);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 8);
  CHECK(command(card, 12) == 0x00);

  CHECK(command(card, 24, 9) == 0x00);
  static_cast<void>(card.exchange(0xFE));
  for (int index = 0; index < 514; ++index) {
    static_cast<void>(card.exchange(0x5A));
  }
  CHECK(card.exchange(0xFF) == 0x05);
  DiskImage::Sector sector{};
  REQUIRE(image->read(9, sector));
  CHECK(sector[0] == 0x5A);
  CHECK(sector[511] == 0x5A);

  skip(card, 2);
  CHECK(command(card, 17, kSectors) == 0x00);
  CHECK(card.exchange(0xFF) == 0x08); // past the end
}

TEST_CASE("SD card: blocks written one after another, and its name", "[x16][specnext]") {
  const auto image = DiskImage::open(numbered_sectors());
  SdCard card;
  card.insert(image);
  start(card);
  CHECK(command(card, 10) == 0x00);
  CHECK(next_byte(card) == 0xFE);
  skip(card, 3);
  CHECK(card.exchange(0xFF) == 'V');
  skip(card, 14);

  CHECK(command(card, 25, 20) == 0x00);
  for (const int value : {0x21, 0x22}) {
    static_cast<void>(card.exchange(0xFC));
    for (int index = 0; index < 514; ++index) {
      static_cast<void>(card.exchange(static_cast<std::uint8_t>(value)));
    }
    CHECK(card.exchange(0xFF) == 0x05);
    skip(card, 2);
  }
  static_cast<void>(card.exchange(0xFD));
  skip(card, 2);
  CHECK(command(card, 13) == 0x00);
  DiskImage::Sector sector{};
  REQUIRE(image->read(20, sector));
  CHECK(sector[511] == 0x21);
  REQUIRE(image->read(21, sector));
  CHECK(sector[0] == 0x22);
  REQUIRE(image->read(22, sector));
  CHECK(sector[0] == 22);
}

TEST_CASE("SD card: a file out of its image", "[x16][specnext]") {
  std::vector<std::uint8_t> tiles(70000);
  for (std::size_t index = 0; index < tiles.size(); ++index) {
    tiles[index] = static_cast<std::uint8_t>(index * 7 >> 3);
  }
  const std::vector<CardFile> files{{"machines/next/a Long Name.rom", tiles}, {"TOP.BIN", {1, 2, 3}}};
  const auto card = DiskImage::open(make_fat32_card(files));
  CHECK(read_fat32_file(*card, "Machines/NEXT/a long name.ROM", 70000) == tiles);
  CHECK(read_fat32_file(*card, "top.bin", 100) == files[1].data);
  CHECK(read_fat32_file(*card, "machines/next/a long name.rom", 69999).empty());
  CHECK(read_fat32_file(*card, "machines/other/x", 100).empty());
  CHECK(read_fat32_file(*card, "machines/next", 100).empty());
  CHECK(read_fat32_file(*DiskImage::open(numbered_sectors()), "top.bin", 100).empty());
}

TEST_CASE("SD card: a state in the middle of a block", "[x16]") {
  const auto image = DiskImage::open(numbered_sectors());
  SdCard card;
  card.insert(image);
  start(card);
  CHECK(command(card, 17, 5) == 0x00);
  CHECK(card.exchange(0xFF) == 0xFE);
  std::vector<std::byte> state;
  auto writer = StateArchive::writer(state);
  card.sync_state(writer);
  SdCard other;
  other.insert(image);
  auto reader = StateArchive::reader(state);
  other.sync_state(reader);
  CHECK(other.exchange(0xFF) == 5);
}

TEST_CASE("SD card: one made of files is a FAT32 disk with them on it", "[x16]") {
  const std::vector<CardFile> files{{"AUTOBOOT.X16", {1, 8, 0}},
                                    {"a long name.prg", std::vector<std::uint8_t>(1500, 0x77)},
                                    {"DATA/TILES.BIN", std::vector<std::uint8_t>(513, 0x11)},
                                    {"data/EMPTY", {}}};
  const auto card = make_fat32_card(files);
  CHECK(card == make_fat32_card(files));
  const auto medium = vitrine::media::open_medium(card, "card.img");
  REQUIRE_FALSE(medium.volumes.empty());
  const auto& volume = medium.volumes.front();
  REQUIRE(volume.files);
  CHECK(volume.files->name().find("FAT32") != std::string::npos);
  const auto top = volume.files->list();
  REQUIRE(top.size() == 3);
  CHECK(top[0].name == "AUTOBOOT.X16");
  CHECK(top[1].name == "a long name.prg");
  CHECK(volume.files->read(top[1]).bytes == files[1].data);
  REQUIRE(top[2].folder);
  const auto inside = volume.files->list(&top[2]);
  REQUIRE(inside.size() == 2);
  CHECK(volume.files->read(inside[0]).bytes == files[2].data);
  CHECK(inside[1].size == 0);
}

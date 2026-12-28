// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/sd_card/fat32_card.h"
#include "devices/storage/sd_card/fat32_files.h"
#include "devices/storage/sd_card/fat_volume.h"
#include "devices/storage/sd_card/sd_card.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

TEST_CASE("SD card: files made, changed and removed on a FAT volume", "[x16][aquariusplus]") {
  using vitrine::devices::FatFile;
  using vitrine::devices::FatResult;
  using vitrine::devices::FatVolume;
  constexpr vitrine::devices::FatTime kNow{(2024 - 1980) << 9 | 7 << 5 | 1, 12 << 11};
  const std::vector<CardFile> files{{"GAMES/PONG.BIN", {1, 2, 3}}};
  const auto card = DiskImage::open(make_fat32_card(files));
  FatVolume volume(*card);
  REQUIRE(volume.good());

  std::vector<std::uint8_t> bytes(5000);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 11 >> 2);
  }
  FatFile file;
  REQUIRE(volume.create("games/A longer name.bas", kNow, file) == FatResult::kDone);
  CHECK(volume.write(file, 0, bytes, kNow) == bytes.size());
  const std::vector<std::uint8_t> patch{9, 8, 7};
  CHECK(volume.write(file, 4998, patch, kNow) == patch.size());
  std::copy_n(patch.begin(), 2, bytes.begin() + 4998);
  bytes.push_back(7);
  CHECK(read_fat32_file(*card, "GAMES/a longer name.BAS", 6000) == bytes);
  const auto again = volume.at(file.place);
  REQUIRE(again);
  CHECK(again->size == 5001);
  CHECK(again->short_name == "ALONGE~1.BAS");
  std::vector<std::uint8_t> middle(600);
  CHECK(volume.read(*again, 4900, middle) == 101);
  CHECK(std::equal(middle.begin(), middle.begin() + 101, bytes.begin() + 4900));

  CHECK(volume.make_folder("Saved Games", kNow) == FatResult::kDone);
  CHECK(volume.make_folder("SAVED GAMES", kNow) == FatResult::kExists);
  CHECK(volume.make_folder("nowhere/x", kNow) == FatResult::kNotFound);
  CHECK(volume.make_folder("what?", kNow) == FatResult::kBadName);
  CHECK(volume.rename("games/a longer name.bas", "Saved Games/NEW.BAS") == FatResult::kDone);
  CHECK(volume.rename("games", "saved games/inner") == FatResult::kDone);
  CHECK(volume.rename("saved games", "saved games/inner/loop") == FatResult::kDenied);
  CHECK(read_fat32_file(*card, "saved games/new.bas", 6000) == bytes);
  CHECK(read_fat32_file(*card, "saved games/inner/pong.bin", 10) == files[0].data);
  CHECK(volume.remove("saved games") == FatResult::kNotEmpty);
  CHECK(volume.remove("saved games/new.bas") == FatResult::kDone);
  CHECK_FALSE(volume.find("saved games/new.bas"));
  CHECK(volume.create("saved games", kNow, file) == FatResult::kDenied);

  // Enough files that the folder outgrows its cluster.
  for (int number = 0; number < 40; ++number) {
    REQUIRE(volume.create("saved games/file number " + std::to_string(number), kNow, file) == FatResult::kDone);
    CHECK(volume.write(file, 0, patch, kNow) == patch.size());
  }
  const auto medium = vitrine::media::open_medium(card->contents(), "card.img");
  REQUIRE_FALSE(medium.volumes.empty());
  const auto& filing = medium.volumes.front().files;
  REQUIRE(filing);
  const auto top = filing->list();
  REQUIRE(top.size() == 1);
  CHECK(top[0].name == "Saved Games");
  const auto inside = filing->list(&top[0]);
  REQUIRE(inside.size() == 41);
  CHECK(filing->read(inside.back()).bytes == patch);
  const auto listed = volume.list("saved games");
  REQUIRE(listed);
  CHECK(listed->size() == 41);
}

TEST_CASE("SD card: a FAT volume that is full", "[aquariusplus]") {
  using namespace vitrine::devices;
  const auto card = DiskImage::open(make_fat32_card({}));
  FatVolume volume(*card);
  FatFile file;
  REQUIRE(volume.create("BIG", {}, file) == FatResult::kDone);
  const std::vector<std::uint8_t> block(1 << 20);
  std::uint32_t at = 0;
  for (std::size_t written = block.size(); written == block.size(); at += static_cast<std::uint32_t>(written)) {
    written = volume.write(file, at, block, {});
  }
  CHECK(at / DiskImage::kSectorBytes > 65'000);
  CHECK(volume.make_folder("MORE", {}) == FatResult::kFull);
  CHECK(volume.remove("BIG") == FatResult::kDone);
  CHECK(volume.make_folder("MORE", {}) == FatResult::kDone);
}

TEST_CASE("SD card: the first and last sectors can be read and written", "[x16][specnext]") {
  const auto image = DiskImage::open(numbered_sectors());
  SdCard card;
  card.insert(image);
  start(card);

  CHECK(command(card, 17, 0) == 0x00);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 0);

  CHECK(command(card, 24, kSectors - 1) == 0x00);
  static_cast<void>(card.exchange(0xFE));
  for (int index = 0; index < 514; ++index) {
    static_cast<void>(card.exchange(0xA5));
  }
  CHECK(card.exchange(0xFF) == 0x05);
  DiskImage::Sector sector{};
  REQUIRE(image->read(kSectors - 1, sector));
  CHECK(sector[0] == 0xA5);
  CHECK(sector[511] == 0xA5);

  CHECK(command(card, 24, kSectors) == 0x00);
  CHECK(card.exchange(0xFF) == 0x08); // The first sector past the end is rejected.
}

TEST_CASE("SD card: application commands need CMD55 immediately before them", "[x16][specnext]") {
  const auto image = DiskImage::open(numbered_sectors());
  SdCard card;
  card.insert(image);
  start(card);

  CHECK(command(card, 0) == 0x01);
  CHECK(command(card, 41, 0x40000000) == 0x01); // ACMD41 without the preceding CMD55 is unknown.
  CHECK(command(card, 55) == 0x01);
  CHECK(command(card, 41, 0x40000000) == 0x00);
  CHECK(command(card, 13) == 0x00);
}

TEST_CASE("SD card: CMD12 stops a block stream before the next read", "[x16][specnext]") {
  const auto image = DiskImage::open(numbered_sectors());
  SdCard card;
  card.insert(image);
  start(card);

  CHECK(command(card, 18, 30) == 0x00);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 30);
  skip(card, 513);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 31);
  CHECK(command(card, 12) == 0x00);

  CHECK(command(card, 17, 33) == 0x00);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 33);
}

TEST_CASE("SD card: a streaming read keeps the same state after restore", "[x16][specnext]") {
  const auto image = DiskImage::open(numbered_sectors());
  SdCard card;
  card.insert(image);
  start(card);
  CHECK(command(card, 18, 40) == 0x00);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 40);

  std::vector<std::byte> state;
  auto writer = StateArchive::writer(state);
  card.sync_state(writer);
  SdCard restored;
  restored.insert(image);
  auto reader = StateArchive::reader(state);
  restored.sync_state(reader);

  skip(card, 513);
  skip(restored, 513);
  CHECK(card.exchange(0xFF) == 0xFE);
  CHECK(restored.exchange(0xFF) == 0xFE);
  CHECK(card.exchange(0xFF) == 41);
  CHECK(restored.exchange(0xFF) == 41);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/agat/agat_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

// Every sector different: its first bytes are its track and number.
std::vector<std::uint8_t> numbered_disk() {
  std::vector<std::uint8_t> disk(agat_disk::kRawSize);
  for (std::size_t at = 0; at < disk.size(); ++at) {
    const std::size_t sector = at / agat_disk::kSectorSize;
    disk[at] = static_cast<std::uint8_t>(sector * 7 + at % agat_disk::kSectorSize * 3);
  }
  return disk;
}

} // namespace

TEST_CASE("An Agat 840K disk keeps its sectors on its tracks", "[agat_disk]") {
  const auto raw = numbered_disk();
  const auto image = agat_disk::Image::load(raw, "dsk");
  for (const std::size_t track : {std::size_t{0}, std::size_t{1}, agat_disk::kTracks - 1}) {
    const auto sectors = image.sectors(track);
    for (std::size_t number = 0; number < sectors.size(); ++number) {
      INFO("track " << track << ", sector " << number);
      REQUIRE(sectors[number].has_value());
      CHECK(sectors[number]->good);
      CHECK(sectors[number]->track == track);
      const std::size_t at = (track * agat_disk::kSectors + number) * agat_disk::kSectorSize;
      CHECK(std::equal(sectors[number]->data.begin(), sectors[number]->data.end(),
                       raw.begin() + static_cast<std::ptrdiff_t>(at)));
    }
  }
  CHECK(image.track(0).bytes.size() == image.track(0).sync.size());
  CHECK(std::ranges::count(image.track(0).sync, 1) == 2 * static_cast<std::ptrdiff_t>(agat_disk::kSectors));
}

TEST_CASE("An Agat 840K disk goes back to its file as it came", "[agat_disk]") {
  auto raw = numbered_disk();
  const std::string header = "Agathe emulator virtual disk\r\n\x1A";
  std::vector<std::uint8_t> file(header.begin(), header.end());
  file.resize(256);
  file.insert(file.end(), raw.begin(), raw.end());
  file.insert(file.end(), 128, 0x55);
  for (const auto& data : {raw, file}) {
    CHECK(agat_disk::Image::recognises(data));
    const auto written = agat_disk::Image::load(data, "dsk").export_image();
    CHECK(written.extension == "dsk");
    CHECK(written.data == data);
  }
}

TEST_CASE("An Agat disk that a .dsk can't hold becomes an AIM", "[agat_disk]") {
  auto image = agat_disk::Image::load(numbered_disk(), "dsk");
  CHECK_FALSE(image.has_writes());
  for (std::size_t at = 0; at < image.track(5).bytes.size(); ++at) { // unformatted
    image.write(5, at, 0xAA, false);
  }
  CHECK(image.has_writes());
  const auto written = image.export_image();
  CHECK(written.extension == "aim");
  const auto again = agat_disk::Image::load(written.data, "aim");
  CHECK_FALSE(again.sectors(5)[0].has_value());
  CHECK(again.sectors(6)[20]->data == image.sectors(6)[20]->data);
  CHECK(again.sectors(159)[20]->good);
}

TEST_CASE("An Agat disk's nibbles are laid out again", "[agat_disk]") {
  constexpr std::size_t kSectorBytes = 282;
  std::vector<std::uint8_t> nib(947520, 0xAA);
  for (std::size_t sector = 0; sector < nib.size() / kSectorBytes; ++sector) {
    auto* bytes = nib.data() + sector * kSectorBytes;
    bytes[15] = 0xFE;
    bytes[16] = static_cast<std::uint8_t>(sector / agat_disk::kSectors);
    bytes[17] = static_cast<std::uint8_t>(sector % agat_disk::kSectors);
    bytes[18] = 0xA5; // some disks are protected by another end than 5A
    bytes[24] = static_cast<std::uint8_t>(sector);
  }
  const auto image = agat_disk::Image::load(nib, "nib");
  const auto sectors = image.sectors(100);
  REQUIRE(sectors[3].has_value());
  CHECK(sectors[3]->good);
  CHECK(sectors[3]->track == 100);
  const auto& track = image.track(100).bytes;
  CHECK(std::ranges::count(track, 0xA5) >= std::ptrdiff_t{agat_disk::kSectors});
  CHECK(sectors[3]->data[0] == static_cast<std::uint8_t>(100 * agat_disk::kSectors + 3));
}

TEST_CASE("An Agat disk's nibbles keep a protected disk's long field and the bytes after a sector", "[agat_disk]") {
  constexpr std::size_t kSectorBytes = 282;
  std::vector<std::uint8_t> nib(947520, 0xAA);
  const auto mark = [&](std::size_t sector, std::uint8_t third) {
    auto* bytes = nib.data() + sector * kSectorBytes;
    bytes[13] = 0x95;
    bytes[14] = 0x6A;
    bytes[15] = 0xFE;
    bytes[17] = third;
  };
  mark(0, 0);
  mark(1, 0xAA); // runs on through sectors 2 to 19
  mark(20, 20);
  for (std::size_t at = kSectorBytes + 24; at < 20 * kSectorBytes; ++at) {
    nib[at] = static_cast<std::uint8_t>(at * 7);
  }
  nib[0] = 0x1E; // after sector 20, a turn on
  nib[1] = 0xB3;
  const std::vector<std::uint8_t> field(nib.begin() + kSectorBytes + 24, nib.begin() + 20 * kSectorBytes);
  const auto image = agat_disk::Image::load(nib, "nib");
  const auto& track = image.track(0).bytes;
  CHECK_FALSE(std::ranges::search(track, field).empty());
  CHECK_FALSE(std::ranges::search(track, std::array<std::uint8_t, 4>{0x5A, 0x1E, 0xB3, 0xAA}).empty());
  CHECK(track.size() <= 6250);
  CHECK(image.sectors(0)[20].has_value());
}

TEST_CASE("Other sizes are no Agat 840K disk", "[agat_disk]") {
  for (const std::size_t size :
       {std::size_t{0}, std::size_t{143360}, agat_disk::kRawSize - 1, agat_disk::kRawSize + 257}) {
    const std::vector<std::uint8_t> data(size);
    CHECK_FALSE(agat_disk::Image::recognises(data));
    CHECK_THROWS_AS(agat_disk::Image::load(data, "dsk"), std::runtime_error);
  }
}

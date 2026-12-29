// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/nas_dos/nas_dos.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

using namespace vitrine;
using devices::NasDos;

namespace {

using Bytes = std::vector<std::uint8_t>;

void put(Bytes& disk, std::size_t at, std::string_view text) {
  std::ranges::copy(text, disk.begin() + static_cast<std::ptrdiff_t>(at));
}

void add_file(Bytes& disk, std::size_t place, std::string_view name, std::uint8_t track, std::uint8_t sector,
              std::uint8_t sectors) {
  const std::size_t at = NasDos::kDirectory + place * 16;
  put(disk, at, name);
  const std::array<std::uint8_t, 8> rest{0x03, 0x10, 0x00, 0x10, track, sector, sectors, 0};
  std::ranges::copy(rest, disk.begin() + static_cast<std::ptrdiff_t>(at + 8));
}

Bytes disk_of(std::size_t sides) {
  Bytes disk(sides * NasDos::kSide, 0xFF);
  put(disk, NasDos::kName, "GAMES   ");
  add_file(disk, 0, "FIRST   ", 1, 1, 3);
  add_file(disk, 1, "\xFE" "LD     ", 1, 4, 2); // deleted
  add_file(disk, 2, "LAST    ", 1, 16, 2);      // on two tracks
  return disk;
}

} // namespace

TEST_CASE("NAS-DOS: a disk is known by its directory", "[nascom][floppy]") {
  auto disk = disk_of(1);
  CHECK(devices::is_nas_dos_disk(disk, disk.size()));
  CHECK_FALSE(devices::is_nas_dos_disk(disk, disk.size() + 1));
  CHECK(devices::nas_dos_has(disk, "LAST"));
  CHECK_FALSE(devices::nas_dos_has(disk, "OLD"));
  disk[NasDos::kName + 0x40] = 0;
  CHECK_FALSE(devices::is_nas_dos_disk(disk, disk.size()));
  CHECK_FALSE(devices::is_nas_dos_disk(Bytes(NasDos::kSide, 0xFF), NasDos::kSide)); // no name: not formatted
  CHECK_FALSE(devices::is_nas_dos_disk(Bytes(NasDos::kSide, 0xE5), NasDos::kSide));
}

TEST_CASE("Media: the files of a NAS-DOS disk are listed and read", "[media][nascom]") {
  auto disk = disk_of(1);
  constexpr std::size_t kLast = (16 + 15) * NasDos::kSector;
  std::fill_n(disk.begin() + kLast, 2 * NasDos::kSector, std::uint8_t{0x5A});
  const auto files = media::open_nas_dos(std::make_shared<media::MemorySource>(disk));
  REQUIRE(files != nullptr);
  CHECK(files->label() == "GAMES");
  CHECK(files->free_bytes() == (NasDos::kSectors - 16 - 5) * NasDos::kSector);
  const auto list = files->list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "FIRST");
  CHECK(list[0].kind == "start &1003, load &1000");
  CHECK(list[1].name == "LAST");
  const auto last = files->read(list[1]);
  CHECK(last.whole());
  CHECK(last.bytes == Bytes(2 * NasDos::kSector, 0x5A));
}

TEST_CASE("Media: a damaged NAS-DOS directory is read in bounds", "[media][nascom]") {
  for (std::size_t at = NasDos::kName; at < NasDos::kDirectory + 48; ++at) {
    for (const std::uint8_t value : {0x00, 0x4F, 0x80, 0xFE, 0xFF}) {
      auto disk = disk_of(1);
      disk[at] = value;
      const auto files = media::open_nas_dos(std::make_shared<media::MemorySource>(disk));
      if (files == nullptr) {
        continue;
      }
      for (const auto& file : files->list()) {
        CHECK(files->read(file).bytes.size() <= NasDos::kSide);
      }
    }
  }
}

TEST_CASE("Media: a NAS-DOS disk of two sides opens", "[media][nascom]") {
  // the image has the sides' tracks in turn, and this disk's files are on the first side
  const auto side = disk_of(1);
  Bytes disk(2 * NasDos::kSide, 0xFF);
  constexpr std::size_t kTrack = NasDos::kTrackSectors * NasDos::kSector;
  for (std::size_t track = 0; track < NasDos::kTracks; ++track) {
    std::copy_n(side.begin() + static_cast<std::ptrdiff_t>(track * kTrack), kTrack,
                disk.begin() + static_cast<std::ptrdiff_t>(2 * track * kTrack));
  }
  const auto medium = media::open_medium(disk, "games.dsk");
  REQUIRE(medium.format() != nullptr);
  CHECK(medium.format()->id == "nasdos");
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files != nullptr);
  CHECK(medium.volumes[0].files->list().size() == 2);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <vector>

namespace media = vitrine::media;

TEST_CASE("Lynx check: a small disk is sound", "[media][check][lynx-dos]") {
  std::vector<std::uint8_t> image(16 * 256, 0);
  std::memcpy(image.data() + 16, "Lynx disks, Copyright", 21);
  image[8] = 1;
  image[12] = 16;

  constexpr std::size_t kRecordTable = 4 * 256;
  // Record 3 contains the table's one block.
  image[kRecordTable + 3 * 32 + 8] = 160;
  image[kRecordTable + 3 * 32 + 16] = 5;

  // Block 5 holds records 1 and 2.
  constexpr std::size_t kTableBlock = 5 * 256;
  image[kTableBlock + 1 * 32] = 0xFF;
  image[kTableBlock + 1 * 32 + 8] = 32;
  image[kTableBlock + 1 * 32 + 16] = 6;
  image[kTableBlock + 2 * 32 + 9] = 1; // 256 bytes
  image[kTableBlock + 2 * 32 + 16] = 7;

  // The root folder has one file.
  constexpr std::size_t kFolderBlock = 6 * 256;
  std::memcpy(image.data() + kFolderBlock, "FILE", 4);
  image[kFolderBlock + 30] = 2;

  const auto faults_of = [](std::vector<std::uint8_t> disk) {
    const auto files = media::open_lynx_dos(std::make_shared<media::MemorySource>(std::move(disk)));
    REQUIRE(files != nullptr);
    CHECK(files->can_check());
    media::Faults faults;
    files->check(faults);
    return faults.found().size();
  };
  CHECK(faults_of(image) == 0);
  // a second file with the first one's block
  std::memcpy(image.data() + kFolderBlock + 32, "MORE", 4);
  image[kFolderBlock + 32 + 30] = 4;
  image[kTableBlock + 1 * 32 + 8] = 64;
  image[kTableBlock + 4 * 32 + 8] = 100;
  image[kTableBlock + 4 * 32 + 16] = 7;
  CHECK(faults_of(image) == 1);
}

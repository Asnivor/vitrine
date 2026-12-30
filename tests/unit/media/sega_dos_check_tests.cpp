// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/check.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

namespace media = vitrine::media;

TEST_CASE("Sega Disk BASIC check: a formatted disk is sound", "[media][check][sega-dos]") {
  constexpr std::size_t kSize = 163840;
  constexpr std::size_t kDirectory = 20 * 16 * 256;
  std::vector<std::uint8_t> image(kSize, 0);
  for (std::size_t block = 80; block < 84; ++block) {
    image[kDirectory + 0xC00 + block] = 0xFE;
  }
  for (std::size_t block = 0; block < 160; ++block) {
    if (block < 80 || block >= 84) {
      image[kDirectory + 0xC00 + block] = 0xFF;
    }
  }
  const auto faults_of = [](std::vector<std::uint8_t> disk) {
    const auto files = media::open_sega_dos(std::make_shared<media::MemorySource>(std::move(disk)));
    REQUIRE(files != nullptr);
    CHECK(files->can_check());
    media::Faults faults;
    files->check(faults);
    return faults.found().size();
  };
  CHECK(faults_of(image) == 0);
  image[kDirectory + 0xC00 + 7] = 0xC2; // used, and no file has it
  constexpr std::string_view kEntry = "TEST    .BAS";
  std::ranges::copy(kEntry, image.begin() + kDirectory);
  image[kDirectory + 12] = 5;
  image[kDirectory + 0xC00 + 5] = 0xC1;
  CHECK(faults_of(image) == 1);
  image[kDirectory + 0xC00 + 7] = 0xFF;
  CHECK(faults_of(image) == 0);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <vector>

namespace media = vitrine::media;

TEST_CASE("PCOS check: a small disk is sound", "[media][check][pcos]") {
  std::vector<std::uint8_t> image(35 * 2 * 16 * 256, 0);
  constexpr std::size_t kDirectorySector = 0x202;
  constexpr std::size_t kEntry = kDirectorySector * 256;
  std::memcpy(image.data() + kEntry, "TEST", 4);
  image[kEntry + 14] = 0;
  image[kEntry + 15] = 0;
  image[kEntry + 16] = 0x01;
  image[kEntry + 17] = 0x10;

  constexpr std::size_t kHeaderSector = 272;
  auto header = image.begin() + static_cast<std::ptrdiff_t>(kHeaderSector * 256);
  header[0] = 0;
  header[1] = 0;
  header[2] = 1;
  header[3] = 0;
  header[4] = 0;
  header[5] = 1;
  header[0x18] = 0;
  header[0x19] = 0;
  header[0x1A] = 0x01;
  header[0x1B] = 0x10;
  header[0x1C] = 0;
  header[0x1D] = 1;

  const auto source = std::make_shared<vitrine::media::MemorySource>(std::move(image));
  const auto files = media::open_pcos(source);
  REQUIRE(files != nullptr);
  CHECK(files->can_check());
  vitrine::media::Faults faults;
  files->check(faults);
  CHECK(faults.found().empty());
}

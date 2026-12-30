// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/check.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace media = vitrine::media;

TEST_CASE("HDOS check: an empty disk is sound", "[media][check][hdos]") {
  std::vector<std::uint8_t> image(400 * 256, 0);
  constexpr std::size_t kLabel = 9 * 256;
  image[kLabel + 3] = 200;
  image[kLabel + 5] = 100;
  image[kLabel + 7] = 1;
  constexpr std::size_t kDirectory = 200 * 256;
  image[kDirectory + 507] = 23;
  image[kDirectory + 508] = 200;
  const auto source = std::make_shared<vitrine::media::MemorySource>(std::move(image));
  const auto files = media::open_hdos(source);
  REQUIRE(files != nullptr);
  CHECK(files->can_check());
  vitrine::media::Faults faults;
  files->check(faults);
  CHECK(faults.found().empty());
}

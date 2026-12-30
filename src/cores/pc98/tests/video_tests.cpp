// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/clock.h"
#include "cores/pc98/video.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace vitrine::cores::pc98 {

// The first field comes before a program has set the uPD7220s. Each of its lines takes two of the picture's rows.
TEST_CASE("The PC-98's first field at 15 kHz stays inside the picture", "[pc98]") {
  const std::vector<std::uint8_t> characters(0x2000);
  const std::vector<std::uint8_t> kanji(0x48000);
  CharacterGenerator generator(characters, kanji);
  Video video({.scan = Video::Scan::k15kHz}, generator);
  video.reset(0);
  video.run_to(kTicksPerSecond / 100); // some 170 lines
  CHECK(video.displaying());
  video.run_to(kTicksPerSecond * 18 / 1000); // some 300
  CHECK_FALSE(video.displaying());
}

} // namespace vitrine::cores::pc98

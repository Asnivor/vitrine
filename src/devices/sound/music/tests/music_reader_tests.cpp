// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/music/tracker/pt3.h"
#include "devices/sound/music/vgm/vgm.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace vitrine::devices {

TEST_CASE("[music_reader] VGM fields with high bytes are read as unsigned values", "[music_reader]") {
  std::vector<std::uint8_t> bytes(0x40, 0);
  std::memcpy(bytes.data(), "Vgm ", 4);
  bytes[8] = 0x71;
  bytes[9] = 0x01;
  bytes[0x34] = 0xFF;
  bytes[0x35] = 0xFF;
  bytes[0x36] = 0xFF;
  bytes[0x37] = 0xFF;
  std::string error;
  CHECK_FALSE(vgm::parse(bytes, &error).has_value());
  CHECK_FALSE(error.empty());
}

TEST_CASE("[music_reader] PT3 position lists stop at the format limit", "[music_reader]") {
  std::vector<std::uint8_t> bytes(201 + 256, 0);
  std::memcpy(bytes.data(), "ProTracker 3.", 13);
  bytes[13] = '5';
  bytes[99] = 0;
  bytes[100] = 3;
  for (std::size_t i = 201; i < bytes.size(); ++i) {
    bytes[i] = 0;
  }
  std::string error;
  const auto module = ay::parse_pt3(bytes, &error);
  REQUIRE(module.has_value());
  CHECK(module->positions.size() <= 255);
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/nascom/nas.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::devices {

TEST_CASE("NAS text memory lines", "[nascom]") {
  const std::string text = "1000 11 22 33\n2000\tA5 ff\n3000 01 02 03 04 05 06 07 08 09\x1F";
  std::vector<std::uint8_t> image(text.begin(), text.end());
  const auto lines = read_nas(image);
  REQUIRE(lines);
  REQUIRE(lines->size() == 3);
  CHECK((*lines)[0].address == 0x1000);
  CHECK((*lines)[0].bytes == std::vector<std::uint8_t>{0x11, 0x22, 0x33});
  CHECK((*lines)[1].address == 0x2000);
  CHECK((*lines)[1].bytes == std::vector<std::uint8_t>{0xA5, 0xFF});
  CHECK((*lines)[2].address == 0x3000);
  CHECK((*lines)[2].bytes.size() == 8); // the format takes at most eight bytes
  CHECK((*lines)[2].bytes.back() == 0x08);
}

TEST_CASE("NAS text damaged lines are refused", "[nascom]") {
  CHECK_FALSE(read_nas(std::vector<std::uint8_t>{}));
  CHECK_FALSE(read_nas(std::vector<std::uint8_t>{'n', 'o', 't', 'e', 's'}));
  const std::string bad = "1000 11 Z2\n";
  std::vector<std::uint8_t> image(bad.begin(), bad.end());
  CHECK_FALSE(read_nas(image));
  const std::string cut = "1000 11";
  image.assign(cut.begin(), cut.end());
  const auto line = read_nas(image);
  REQUIRE(line);
  CHECK((*line)[0].address == 0x1000);
  CHECK((*line)[0].bytes == std::vector<std::uint8_t>{0x11});
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/mc1000_tape/mc1000_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

std::vector<std::uint8_t> cas(std::string_view name) {
  std::vector<std::uint8_t> image(name.begin(), name.end());
  constexpr unsigned kStart = 0x03D5;
  constexpr unsigned kSize = 200;
  for (const unsigned address : {kStart, kStart + kSize}) {
    image.push_back(static_cast<std::uint8_t>(address & 0xFF));
    image.push_back(static_cast<std::uint8_t>(address >> 8));
  }
  for (unsigned index = 0; index < kSize; ++index) {
    image.push_back(static_cast<std::uint8_t>(index * 13));
  }
  return image;
}

} // namespace

TEST_CASE("MC-1000 tapes: a file goes onto tape and comes back", "[tape][mc1000]") {
  const auto basic = cas("HELLO\r");
  REQUIRE(devices::is_mc1000_cas(basic));
  const auto file = devices::decode_mc1000_tape(devices::mc1000_tape_blocks(basic));
  REQUIRE(file.has_value());
  CHECK(file->name() == "HELLO");
  CHECK(file->is_basic());
  CHECK(file->start == 0x03D5);
  CHECK(file->data == devices::read_mc1000_cas(basic).data);
  CHECK(file->data.size() == 200);

  const auto code = cas(std::string_view("\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 14));
  const auto game = devices::decode_mc1000_tape(devices::mc1000_tape_blocks(code));
  REQUIRE(game.has_value());
  CHECK_FALSE(game->is_basic());
  CHECK(game->data.size() == 200);
}

TEST_CASE("MC-1000 tapes: other files", "[tape][mc1000]") {
  auto image = cas("HELLO\r");
  image.pop_back();
  CHECK_FALSE(devices::is_mc1000_cas(image));
  CHECK_THROWS_AS(devices::mc1000_tape_blocks(image), devices::TapeFormatError);
  CHECK_FALSE(devices::is_mc1000_cas(std::vector<std::uint8_t>(5)));
  CHECK_FALSE(devices::decode_mc1000_tape({}).has_value());
}

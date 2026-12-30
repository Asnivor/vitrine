// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/jr100_prg/jr100_prg.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::devices;

std::vector<std::uint8_t> prg(const std::string& name, std::uint32_t address, std::uint32_t flag,
                              const std::vector<std::uint8_t>& data) {
  std::vector<std::uint8_t> image = {'P', 'R', 'O', 'G'};
  const auto add = [&image](std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
      image.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFF));
    }
  };
  add(1);
  add(static_cast<std::uint32_t>(name.size()));
  image.insert(image.end(), name.begin(), name.end());
  add(address);
  add(static_cast<std::uint32_t>(data.size()));
  add(flag);
  image.insert(image.end(), data.begin(), data.end());
  return image;
}

} // namespace

TEST_CASE("JR-100 PRG: what a file says", "[tape][jr100_prg]") {
  const auto image = prg("ASCEND", 0x300, 1, {0x36, 0x37, 0xBD});
  REQUIRE(is_jr100_prg(image));
  const auto program = read_jr100_prg(image);
  CHECK(program.name == "ASCEND");
  CHECK(program.address == 0x300);
  CHECK(program.machine_code);
  CHECK(program.data == std::vector<std::uint8_t>{0x36, 0x37, 0xBD});
  CHECK_FALSE(read_jr100_prg(prg("", 0x246, 0, {1})).machine_code);
}

TEST_CASE("JR-100 PRG: damaged files", "[tape][jr100_prg]") {
  auto image = prg("A", 0x300, 1, {1, 2, 3});
  image.pop_back();
  CHECK_FALSE(is_jr100_prg(image));
  CHECK_THROWS_AS(read_jr100_prg(image), TapeFormatError);
  CHECK_FALSE(is_jr100_prg(prg("A", 0xFFFF, 1, {1, 2})));
  CHECK_FALSE(is_jr100_prg(prg("A", 0x300, 1, {})));
  image = prg("A", 0x300, 1, {1});
  image[4] = 2;
  CHECK_FALSE(is_jr100_prg(image));
  CHECK_FALSE(is_jr100_prg({}));
}

TEST_CASE("JR-100 PRG: the tape", "[tape][jr100_prg]") {
  const auto blocks = jr100_tape_blocks(read_jr100_prg(prg("AB", 0x300, 1, {0xFF})));
  REQUIRE(blocks.size() == 2);
  const auto& header = blocks[0].data;
  REQUIRE(header.size() == 32);
  CHECK(header[0] == 'A');
  CHECK(header[2] == 0);
  CHECK(header[16] == 0x03);
  CHECK(header[17] == 0x00);
  CHECK(header[19] == 0x01);
  CHECK(header[20] == 0x4D);
  // 255 ones of eight half waves, a zero of four, and then ones
  constexpr std::size_t kLeader = 255 * 8;
  const auto& periods = blocks[1].periods;
  REQUIRE(periods.size() > kLeader + 4);
  CHECK(periods[kLeader - 1] == 743);
  CHECK(periods[kLeader] == 1486);
  CHECK(periods[kLeader + 3] == 1486);
  CHECK(periods[kLeader + 4] == 743);
}

TEST_CASE("JR-100 PRG rejects every cut prefix", "[tape][jr100_prg][damage]") {
  const auto image = prg("CUT", 0x300, 1, {0x36, 0x37, 0xBD});
  for (std::size_t length = 0; length <= image.size(); ++length) {
    std::vector<std::uint8_t> prefix(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    if (length == image.size()) {
      CHECK(is_jr100_prg(prefix));
      CHECK_NOTHROW(read_jr100_prg(prefix));
    } else {
      CHECK_FALSE(is_jr100_prg(prefix));
      CHECK_THROWS_AS(read_jr100_prg(prefix), TapeFormatError);
    }
  }
}

TEST_CASE("JR-100 PRG rejects empty, FF and zero-only images", "[tape][jr100_prg][damage]") {
  CHECK_FALSE(is_jr100_prg({}));
  CHECK_THROWS_AS(read_jr100_prg({}), TapeFormatError);

  const std::vector<std::uint8_t> ff(300, 0xFF);
  CHECK_FALSE(is_jr100_prg(ff));
  CHECK_THROWS_AS(read_jr100_prg(ff), TapeFormatError);

  const std::vector<std::uint8_t> zeroes(300, 0);
  CHECK_FALSE(is_jr100_prg(zeroes));
  CHECK_THROWS_AS(read_jr100_prg(zeroes), TapeFormatError);
}

TEST_CASE("JR-100 PRG name lengths use only the two sizes allowed", "[tape][jr100_prg][damage]") {
  CHECK(is_jr100_prg(prg(std::string(256, 'N'), 0, 0, {1})));
  CHECK_FALSE(is_jr100_prg(prg(std::string(257, 'N'), 0, 0, {1})));

  auto image = prg("A", 0, 0, {1});
  image[8] = 0xFF;
  image[9] = 0xFF;
  image[10] = 0xFF;
  image[11] = 0xFF;
  CHECK_FALSE(is_jr100_prg(image));
  CHECK_THROWS_AS(read_jr100_prg(image), TapeFormatError);
}

TEST_CASE("JR-100 PRG address and length limits do not cross the memory map", "[tape][jr100_prg][damage]") {
  CHECK(is_jr100_prg(prg("A", 0xFFFF, 0, {1})));
  CHECK_FALSE(is_jr100_prg(prg("A", 0xFFFF, 0, {1, 2})));
  CHECK_FALSE(is_jr100_prg(prg("A", 0, 0, {})));

  CHECK_FALSE(is_jr100_prg(prg("A", 0, 0, std::vector<std::uint8_t>(0x10001, 0))));
  auto image = prg("A", 0, 0, {1});
  image[17] = 0xFF;
  image[18] = 0xFF;
  image[19] = 0xFF;
  image[20] = 0xFF;
  CHECK_FALSE(is_jr100_prg(image));
  CHECK_THROWS_AS(read_jr100_prg(image), TapeFormatError);
}

TEST_CASE("JR-100 PRG middle of a header is never accepted", "[tape][jr100_prg][damage]") {
  const auto image = prg("MIDDLE", 0x1234, 1, {0x10, 0x20, 0x30, 0x40});
  for (std::size_t length = 4; length < 12; ++length) {
    std::vector<std::uint8_t> prefix(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    CHECK_FALSE(is_jr100_prg(prefix));
  }
  for (std::size_t length = 12; length < 24; ++length) {
    std::vector<std::uint8_t> prefix(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    CHECK_FALSE(is_jr100_prg(prefix));
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/nex/nex.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::devices {

TEST_CASE("NEX header, ULA screen and bank blocks", "[nex]") {
  std::vector<std::uint8_t> image(512 + 0x1B00 + 0x4000 + 0x4000);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '2';
  image[8] = 1;
  image[10] = 0x02; // ULA
  image[11] = 3;
  image[12] = 0x34;
  image[13] = 0x12;
  image[14] = 0x78;
  image[15] = 0x56;
  image[18 + 5] = 1;
  image[18 + 2] = 1;
  image[139] = 4;
  image[512] = 0x11;
  image[512 + 0x1B00 - 1] = 0x22;
  image[512 + 0x1B00] = 0x33;
  image.back() = 0x99;

  REQUIRE(is_nex(image));
  const NexProgram program = read_nex(image);
  CHECK(program.version == "V1.2");
  CHECK(program.needs_2mb);
  CHECK(program.screen == NexProgram::Screen::Ula);
  CHECK(program.border == 3);
  CHECK(program.stack_pointer == 0x1234);
  CHECK(program.program_counter == 0x5678);
  CHECK(program.entry_bank == 4);
  CHECK(program.banks == 2);
  REQUIRE(program.blocks.size() >= 3);
  CHECK(program.blocks[0].bank == 5);
  CHECK(program.blocks[0].offset == 0);
  CHECK(program.blocks[0].data.front() == 0x11);
  CHECK(program.blocks[0].data.back() == 0x22);
  CHECK(program.blocks[1].bank == 5);
  CHECK(program.blocks[1].data.front() == 0x33);
  CHECK(program.blocks.back().bank == 2);
  CHECK(program.blocks.back().data.back() == 0x99);
}

TEST_CASE("NEX damaged files are refused", "[nex]") {
  CHECK_FALSE(is_nex(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_nex(std::vector<std::uint8_t>{'B', 'a', 'd', '!'}));
  CHECK_THROWS_AS(read_nex(std::vector<std::uint8_t>{}), std::runtime_error);
  std::vector<std::uint8_t> image(512);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '2';
  image[18 + 5] = 1;
  CHECK_THROWS_AS(read_nex(image), std::runtime_error); // bank 5 is missing
}

} // namespace vitrine::devices

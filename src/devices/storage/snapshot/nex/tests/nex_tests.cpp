// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/nex/nex.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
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

TEST_CASE("NEX wide Layer 2 loads five banks after its palette", "[nex]") {
  constexpr std::size_t kWideBanks = 5;
  std::vector<std::uint8_t> image(512 + 512 + kWideBanks * 0x4000);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '3';
  image[10] = 0x40;
  image[152] = 1;
  image[512] = 0x12;
  image[512 + 511] = 0x34;
  image[512 + 512] = 0x56;
  image.back() = 0x78;

  const NexProgram program = read_nex(image);

  CHECK(program.version == "V1.3");
  CHECK(program.screen == NexProgram::Screen::Layer2Wide);
  CHECK(program.palette.size() == 512);
  CHECK(program.palette.front() == 0x12);
  CHECK(program.palette.back() == 0x34);
  REQUIRE(program.blocks.size() == kWideBanks);
  for (std::size_t place = 0; place < kWideBanks; ++place) {
    CHECK(program.blocks[place].bank == static_cast<int>(9 + place));
    CHECK(program.blocks[place].offset == 0);
  }
  CHECK(program.blocks.front().data.front() == 0x56);
  CHECK(program.blocks.back().data.back() == 0x78);
  CHECK(program.appended == 0);
}

TEST_CASE("NEX tilemap records all four hardware registers", "[nex]") {
  std::vector<std::uint8_t> image(512);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '3';
  image[10] = 0x40;
  image[152] = 3;
  // Tilemap uses Next registers 6Bh, 6Ch, 6Eh and 6Fh, in that order.
  image[154] = 0x12;
  image[155] = 0x34;
  image[156] = 0x56;
  image[157] = 0x78;

  const NexProgram program = read_nex(image);

  CHECK(program.screen == NexProgram::Screen::Tilemap);
  CHECK(program.tilemap == std::array<std::uint8_t, 4>{0x12, 0x34, 0x56, 0x78});
  CHECK(program.palette.empty());
  CHECK(program.blocks.empty());
  CHECK(program.banks == 0);
}

TEST_CASE("NEX LoRes loads both halves of bank 5", "[nex]") {
  constexpr std::size_t kTimexHalf = 0x1800;
  std::vector<std::uint8_t> image(512 + kTimexHalf * 2);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '2';
  // Bit 2 selects LoRes and bit 7 suppresses a separate palette.
  image[10] = 0x04 | 0x80;
  image[512] = 0x11;
  image[512 + kTimexHalf - 1] = 0x22;
  image[512 + kTimexHalf] = 0x33;
  image.back() = 0x44;

  const NexProgram program = read_nex(image);

  CHECK(program.screen == NexProgram::Screen::LoRes);
  CHECK(program.palette.empty());
  REQUIRE(program.blocks.size() == 2);
  CHECK(program.blocks[0].bank == 5);
  CHECK(program.blocks[0].offset == 0);
  CHECK(program.blocks[0].data.front() == 0x11);
  CHECK(program.blocks[0].data.back() == 0x22);
  CHECK(program.blocks[1].bank == 5);
  CHECK(program.blocks[1].offset == 0x2000);
  CHECK(program.blocks[1].data.front() == 0x33);
  CHECK(program.blocks[1].data.back() == 0x44);
}

TEST_CASE("NEX bank map follows the five common banks in format order", "[nex]") {
  std::vector<std::uint8_t> image(512 + 0x4000 * 2);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '2';
  // Bank 5 comes before bank 0 in the format's loading order.
  image[18 + 5] = 1;
  image[18 + 0] = 1;
  image[512] = 0x55;
  image[512 + 0x4000] = 0x66;
  image.back() = 0x77;

  const NexProgram program = read_nex(image);

  REQUIRE(program.blocks.size() == 2);
  CHECK(program.blocks[0].bank == 5);
  CHECK(program.blocks[0].data.front() == 0x55);
  CHECK(program.blocks[1].bank == 0);
  CHECK(program.blocks[1].data.front() == 0x66);
  CHECK(program.blocks[1].data.back() == 0x77);
  CHECK(program.banks == 2);
  CHECK(program.appended == 0);
}

TEST_CASE("NEX header keeps file handle registers and entry values", "[nex]") {
  std::vector<std::uint8_t> image(512);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '3';
  image[10] = 0x40 | 0x80;
  image[134] = 1;
  image[138] = 0xA5;
  image[139] = 7;
  image[140] = 0xCD;
  image[141] = 0xAB;
  image[152] = 0;

  const NexProgram program = read_nex(image);

  CHECK(program.keeps_registers);
  CHECK(program.screen_colour == 0xA5);
  CHECK(program.entry_bank == 7);
  CHECK(program.file_handle == 0xABCD);
  CHECK(program.screen == NexProgram::Screen::None);
  CHECK(program.appended == 0);
}

TEST_CASE("NEX cuts after every header and screen prefix throw safely", "[nex][damage]") {
  std::vector<std::uint8_t> image(512 + 0x1B00 + 0x4000);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '2';
  image[10] = 0x02;
  image[18 + 5] = 1;

  for (std::size_t length = 0; length <= 300; ++length) {
    image.resize(length);
    CHECK_THROWS_AS(read_nex(image), std::runtime_error);
  }
}

TEST_CASE("NEX header words accept the largest values and zero", "[nex][damage]") {
  std::vector<std::uint8_t> image(512);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '3';
  image[12] = 0xFF;
  image[13] = 0xFF;
  image[14] = 0xFF;
  image[15] = 0xFF;
  image[140] = 0xFF;
  image[141] = 0xFF;
  image[152] = 0;

  const NexProgram program = read_nex(image);
  CHECK(program.stack_pointer == 0xFFFF);
  CHECK(program.program_counter == 0xFFFF);
  CHECK(program.file_handle == 0xFFFF);
  CHECK(program.border == 0);
  CHECK(program.entry_bank == 0);
  CHECK(program.banks == 0);
  CHECK(program.appended == 0);
}

TEST_CASE("NEX FF and zero headers are handled without allocation", "[nex][damage]") {
  CHECK_FALSE(is_nex(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_nex(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_THROWS_AS(read_nex(std::vector<std::uint8_t>(512, 0)), std::runtime_error);

  std::vector<std::uint8_t> hostile(512, 0xFF);
  std::copy_n(std::string("NextV").begin(), 5, hostile.begin());
  REQUIRE(is_nex(hostile));
  CHECK_THROWS_AS(read_nex(hostile), std::runtime_error);
}

TEST_CASE("NEX cuts through the header data and bank data are refused", "[nex][damage]") {
  std::vector<std::uint8_t> image(512 + 0x1B00 + 0x4000);
  std::copy_n(std::string("NextV").begin(), 5, image.begin());
  image[4] = 'V';
  image[5] = '1';
  image[6] = '.';
  image[7] = '2';
  image[10] = 0x02;
  image[18 + 5] = 1;
  image[18 + 2] = 1;

  for (std::size_t length = 4; length < 512; ++length) {
    std::vector<std::uint8_t> cut(image.begin(), image.begin() + length);
    CHECK_THROWS_AS(read_nex(cut), std::runtime_error);
  }

  for (const std::size_t length : {512 + 0x1800, 512 + 0x1B00 + 0x2000}) {
    std::vector<std::uint8_t> cut(image.begin(), image.begin() + length);
    CHECK(is_nex(cut));
    CHECK_THROWS_AS(read_nex(cut), std::runtime_error);
  }
}

} // namespace vitrine::devices

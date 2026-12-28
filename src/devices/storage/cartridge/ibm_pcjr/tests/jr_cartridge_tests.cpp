// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/ibm_pcjr/jr_cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

namespace {

std::vector<std::uint8_t> program_rom(std::size_t size) {
  std::vector<std::uint8_t> rom(size);
  rom[0] = 0x55;
  rom[1] = 0xaa;
  rom.back() = 0x42;
  return rom;
}

} // namespace

TEST_CASE("[ibm_pcjr] A JRC heading supplies the cartridge address", "[ibm_pcjr]") {
  std::vector<std::uint8_t> image(512 + 0x2000);
  std::copy_n("PCjr Cartridge image file", 25, image.begin());
  image[0x1ce] = 0x00;
  image[0x1cf] = 0xe0;
  image[512] = 0x55;
  image[513] = 0xaa;
  image.back() = 0x42;

  REQUIRE(is_jr_cartridge(image));
  const JrCartridge cartridge = load_jr_cartridge(image);
  CHECK(cartridge.address == 0xe0000);
  REQUIRE(cartridge.bytes.size() == 0x8000);
  CHECK(cartridge.bytes[0] == 0x55);
  CHECK(cartridge.bytes[0x2000] == 0x55);
  CHECK(cartridge.bytes.back() == 0x42);
}

TEST_CASE("[ibm_pcjr] 8K and 16K ROMs repeat through their select space", "[ibm_pcjr]") {
  std::vector<std::uint8_t> rom = program_rom(0x2000);
  JrCartridge cartridge = load_jr_cartridge(rom);
  CHECK(cartridge.address == 0xe0000);
  REQUIRE(cartridge.bytes.size() == 0x8000);
  CHECK(cartridge.bytes[0] == 0x55);
  CHECK(cartridge.bytes[0x6000] == 0x55);

  rom.resize(0x4000);
  rom[0] = 0x55;
  rom[1] = 0xaa;
  rom.back() = 0x42;
  cartridge = load_jr_cartridge(rom);
  CHECK(cartridge.address == 0xe0000);
  CHECK(cartridge.bytes.size() == 0x8000);
  CHECK(cartridge.bytes.back() == 0x42);
}

TEST_CASE("[ibm_pcjr] a two-ROM dump repeats each 8K ROM into 32K", "[ibm_pcjr]") {
  std::vector<std::uint8_t> image(0xa000);
  std::fill(image.begin(), image.begin() + 0x2000, 0x11);
  std::fill(image.begin() + 0x2000, image.end(), 0x22);
  const JrCartridge cartridge = load_jr_cartridge(image);
  CHECK(cartridge.address == 0xe0000);
  REQUIRE(cartridge.bytes.size() == 0x10000);
  CHECK(cartridge.bytes[0] == 0x11);
  CHECK(cartridge.bytes[0x2000] == 0x11);
  CHECK(cartridge.bytes[0x8000] == 0x22);
  CHECK(cartridge.bytes.back() == 0x22);
}

TEST_CASE("[ibm_pcjr] bare headers and damaged sizes are handled", "[ibm_pcjr]") {
  std::vector<std::uint8_t> short_header(128 + 0x2000, 0);
  short_header[128] = 0x55;
  short_header[129] = 0xaa;
  const JrCartridge cartridge = load_jr_cartridge(short_header);
  CHECK(cartridge.address == 0xe0000);
  CHECK(cartridge.bytes.size() == 0x8000);
  CHECK_THROWS_AS(load_jr_cartridge(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_THROWS_AS(load_jr_cartridge(std::vector<std::uint8_t>(0x2000 - 1)), std::runtime_error);
  CHECK_THROWS_AS(load_jr_cartridge(std::vector<std::uint8_t>(0x10001)), std::runtime_error);
  CHECK_FALSE(is_jr_cartridge(std::vector<std::uint8_t>(512)));
}

} // namespace vitrine::devices

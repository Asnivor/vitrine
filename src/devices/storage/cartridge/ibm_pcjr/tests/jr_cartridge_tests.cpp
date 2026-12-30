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

TEST_CASE("[ibm_pcjr] JRC prefixes at every first length remain bounded", "[ibm_pcjr][damage]") {
  std::vector<std::uint8_t> valid(512 + 0x2000);
  std::copy_n("PCjr Cartridge image file", 25, valid.begin());
  valid[0x1CE] = 0;
  valid[0x1CF] = 0xE0;
  valid[512] = 0x55;
  valid[513] = 0xaa;

  for (std::size_t length = 0; length <= 300; ++length) {
    std::vector<std::uint8_t> cut(valid.begin(), valid.begin() + static_cast<std::ptrdiff_t>(length));
    if (length <= 512) {
      CHECK_FALSE(is_jr_cartridge(cut));
    }
    if (length == 0) {
      CHECK_THROWS_AS(load_jr_cartridge(cut), std::runtime_error);
    } else if (length <= 300) {
      try {
        const JrCartridge cartridge = load_jr_cartridge(cut);
        CHECK(cartridge.bytes.size() >= 0x8000);
      } catch (const std::runtime_error&) {
      }
    }
  }
  CHECK_FALSE(is_jr_cartridge(std::vector<std::uint8_t>(512, 0)));
  CHECK_FALSE(is_jr_cartridge(std::vector<std::uint8_t>(512, 0xFF)));
  CHECK_THROWS_AS(load_jr_cartridge(std::vector<std::uint8_t>(511, 0)), std::runtime_error);
}

TEST_CASE("[ibm_pcjr] JRC addresses at zero and maximum are bounded", "[ibm_pcjr][damage]") {
  for (const std::uint16_t segment : {std::uint16_t{0}, std::uint16_t{0x1CE}, std::uint16_t{0xFFFF}}) {
    std::vector<std::uint8_t> image(512 + 0x2000);
    std::copy_n("PCjr Cartridge image file", 25, image.begin());
    image[0x1CE] = static_cast<std::uint8_t>(segment);
    image[0x1CF] = static_cast<std::uint8_t>(segment >> 8);
    image[512] = 0x55;
    image[513] = 0xaa;
    REQUIRE(is_jr_cartridge(image));
    const JrCartridge cartridge = load_jr_cartridge(image);
    CHECK(cartridge.address >= 0xD0000);
    CHECK(cartridge.address + cartridge.bytes.size() <= 0x100000);
  }
}

TEST_CASE("[ibm_pcjr] bare ROM sizes at zero maximum and mid-range are rejected or repeated", "[ibm_pcjr][damage]") {
  for (const std::size_t size : {std::size_t{0}, std::size_t{1}, std::size_t{0x2000 - 1}, std::size_t{0x2001},
                                 std::size_t{0x7FFF}, std::size_t{0x10001}, std::size_t{0xFFFFFFFF}}) {
    if (size > 0x10000) {
      continue;
    }
    std::vector<std::uint8_t> image(size, 0);
    CHECK_THROWS_AS(load_jr_cartridge(image), std::runtime_error);
  }
  std::vector<std::size_t> valid = {0x2000, 0x4000, 0x8000, 0xA000, 0x10000};
  for (const std::size_t size : valid) {
    std::vector<std::uint8_t> image = program_rom(size);
    const JrCartridge cartridge = load_jr_cartridge(image);
    CHECK(cartridge.bytes.size() == (size == 0xA000 ? 0x10000 : (size <= 0x8000 ? 0x8000 : 0x10000)));
  }
}

TEST_CASE("[ibm_pcjr] empty and fixed-byte PCjr images are bounded", "[ibm_pcjr][damage]") {
  CHECK_FALSE(is_jr_cartridge({}));
  CHECK_THROWS_AS(load_jr_cartridge({}), std::runtime_error);
  for (const std::uint8_t byte : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(0x2000, byte);
    CHECK_FALSE(is_jr_cartridge(image));
    const JrCartridge cartridge = load_jr_cartridge(image);
    CHECK(cartridge.address >= 0xD0000);
    CHECK(cartridge.bytes.size() == 0x8000);
  }
  CHECK_THROWS_AS(load_jr_cartridge(std::vector<std::uint8_t>(512, 0xFF)), std::runtime_error);
  CHECK_THROWS_AS(load_jr_cartridge(std::vector<std::uint8_t>(512, 0)), std::runtime_error);
}

} // namespace vitrine::devices

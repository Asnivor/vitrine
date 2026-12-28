// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/cpc/cpc_cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::devices {

namespace {

void put32(std::vector<std::uint8_t>& data, std::size_t at, std::uint32_t value) {
  data[at] = static_cast<std::uint8_t>(value);
  data[at + 1] = static_cast<std::uint8_t>(value >> 8);
  data[at + 2] = static_cast<std::uint8_t>(value >> 16);
  data[at + 3] = static_cast<std::uint8_t>(value >> 24);
}

std::vector<std::uint8_t> cpr(std::vector<std::uint8_t> bank0, std::vector<std::uint8_t> bank1 = {}) {
  std::vector<std::uint8_t> image(12);
  std::copy_n("RIFF", 4, image.begin());
  std::copy_n("AMS!", 4, image.begin() + 8);
  const auto chunk = [&](const char* id, const std::vector<std::uint8_t>& body) {
    const std::size_t at = image.size();
    image.resize(at + 8 + body.size() + (body.size() & 1));
    std::copy_n(id, 4, image.begin() + static_cast<std::ptrdiff_t>(at));
    put32(image, at + 4, static_cast<std::uint32_t>(body.size()));
    std::copy(body.begin(), body.end(), image.begin() + static_cast<std::ptrdiff_t>(at + 8));
  };
  if (!bank0.empty()) {
    chunk("cb00", bank0);
  }
  if (!bank1.empty()) {
    chunk("cb01", bank1);
  }
  put32(image, 4, static_cast<std::uint32_t>(image.size() - 8));
  return image;
}

} // namespace

TEST_CASE("[cpc] A CPR fills 16K banks and unprogrammed bytes", "[cpc]") {
  std::vector<std::uint8_t> bank0{0x12, 0x34, 0x56};
  std::vector<std::uint8_t> bank1{0xaa, 0xbb, 0xcc};
  const std::vector<std::uint8_t> image = cpr(bank0, bank1);
  REQUIRE(is_cpr(image));

  const CpcCartridgeBanks banks = read_cpc_cartridge(image);
  REQUIRE(banks[0].size() == 0x4000);
  REQUIRE(banks[1].size() == 0x4000);
  CHECK(banks[0][0] == 0x12);
  CHECK(banks[0][2] == 0x56);
  CHECK(banks[0][3] == 0xff);
  CHECK(banks[0].back() == 0xff);
  CHECK(banks[1][0] == 0xaa);
  CHECK(banks[1].back() == 0xff);
  CHECK(banks[2].empty());
}

TEST_CASE("[cpc] A raw whole-bank image is split into 16K slots", "[cpc]") {
  std::vector<std::uint8_t> image(2 * 0x4000);
  image[0] = 0x21;
  image.back() = 0x42;
  REQUIRE(is_cpc_banks(image));
  const CpcCartridgeBanks banks = read_cpc_cartridge(image);
  CHECK(banks[0][0] == 0x21);
  CHECK(banks[1].back() == 0x42);
  CHECK(banks[31].empty());
}

TEST_CASE("[cpc] CPC expansion ROM names are terminated with bit seven", "[cpc]") {
  std::vector<std::uint8_t> rom(0x105);
  rom[0] = 1; // 1 is the extension type
  rom[4] = 0x00;
  rom[5] = 0xc1; // C100, name table offset 256
  rom[256] = 'D';
  rom[257] = 'I';
  rom[258] = 'S';
  rom[259] = 'C' | 0x80;
  REQUIRE(is_cpc_rom(rom));
  CHECK(cpc_rom_name(rom) == "DISC");
  rom[259] = 'C';
  CHECK_FALSE(is_cpc_rom(rom));
  CHECK(cpc_rom_name({}).empty());
}

TEST_CASE("[cpc] malformed images throw runtime_error", "[cpc]") {
  CHECK_FALSE(is_cpr(std::vector<std::uint8_t>{'N', 'O', 'T', 'I', 'T'}));
  CHECK_THROWS_AS(read_cpc_cartridge({}), std::runtime_error);

  std::vector<std::uint8_t> image = cpr({}, std::vector<std::uint8_t>{0x12});
  CHECK_THROWS_AS(read_cpc_cartridge(image), std::runtime_error);
  CHECK_THROWS_AS(read_cpc_cartridge(std::vector<std::uint8_t>(33 * 0x4000)), std::runtime_error);

  std::vector<std::uint8_t> cut = cpr(std::vector<std::uint8_t>{0x12});
  cut[16] = 8; // the cb00 chunk claims eight bytes
  cut[17] = 0;
  cut.resize(24);
  CHECK_THROWS_AS(read_cpc_cartridge(cut), std::runtime_error);
}

TEST_CASE("[cpc] CPR prefixes at every length remain bounded", "[cpc][damage]") {
  const std::vector<std::uint8_t> valid = cpr(std::vector<std::uint8_t>{0x12});
  for (std::size_t length = 0; length <= 300; ++length) {
    std::vector<std::uint8_t> cut(valid.begin(),
                                  valid.begin() + static_cast<std::ptrdiff_t>(std::min(length, valid.size())));
    if (length < valid.size()) {
      if (length == 0 || length < 21) {
        CHECK_THROWS_AS(read_cpc_cartridge(cut), std::runtime_error);
      } else {
        const CpcCartridgeBanks banks = read_cpc_cartridge(cut);
        CHECK(banks[0].size() == 0x4000);
      }
    } else {
      const CpcCartridgeBanks banks = read_cpc_cartridge(cut);
      REQUIRE(banks[0].size() == 0x4000);
      CHECK(banks[0][0] == 0x12);
    }
  }
}

TEST_CASE("[cpc] CPR chunk counts lengths and offsets are hostile", "[cpc][damage]") {
  std::vector<std::uint8_t> image = cpr(std::vector<std::uint8_t>{0x12});
  put32(image, 4, 0);
  CHECK_THROWS_AS(read_cpc_cartridge(image), std::runtime_error);
  put32(image, 4, 0xFFFFFFFF);
  const CpcCartridgeBanks banks = read_cpc_cartridge(image);
  CHECK(banks[0].size() == 0x4000);

  for (const std::uint32_t size : {std::uint32_t{0}, std::uint32_t{0xFFFF}, std::uint32_t{0xFFFFFFFF}}) {
    image = cpr(std::vector<std::uint8_t>{0x12});
    put32(image, 16, size);
    if (size == 0) {
      const CpcCartridgeBanks zero = read_cpc_cartridge(image);
      CHECK(zero[0].size() == 0x4000);
      CHECK(zero[0][0] == 0xFF);
    } else {
      CHECK_THROWS_AS(read_cpc_cartridge(image), std::runtime_error);
    }
  }

  image = cpr(std::vector<std::uint8_t>{0x12});
  std::copy_n("cb99", 4, image.begin() + 12);
  CHECK_THROWS_AS(read_cpc_cartridge(image), std::runtime_error);
  CHECK_THROWS_AS(read_cpc_cartridge(std::vector<std::uint8_t>(33 * 0x4000, 0)), std::runtime_error);
}

TEST_CASE("[cpc] fixed-byte hostile images are refused", "[cpc][damage]") {
  CHECK_FALSE(is_cpr({}));
  CHECK_FALSE(is_cpr(std::vector<std::uint8_t>(12, 0)));
  CHECK_FALSE(is_cpr(std::vector<std::uint8_t>(12, 0xFF)));
  CHECK_THROWS_AS(read_cpc_cartridge(std::vector<std::uint8_t>(12, 0)), std::runtime_error);
  CHECK_THROWS_AS(read_cpc_cartridge(std::vector<std::uint8_t>(12, 0xFF)), std::runtime_error);
  CHECK_THROWS_AS(read_cpc_cartridge({}), std::runtime_error);

  std::vector<std::uint8_t> zero(32 * 0x4000, 0);
  REQUIRE(is_cpc_banks(zero));
  const CpcCartridgeBanks banks = read_cpc_cartridge(zero);
  CHECK(banks[0][0] == 0);
  CHECK(banks[31].back() == 0);
  std::vector<std::uint8_t> ff(32 * 0x4000, 0xFF);
  REQUIRE(is_cpc_banks(ff));
  CHECK(read_cpc_cartridge(ff)[31].back() == 0xFF);
}

TEST_CASE("[cpc] expansion ROM numbers and names are bounded", "[cpc][damage]") {
  for (const std::uint8_t first : {std::uint8_t{0}, std::uint8_t{2}, std::uint8_t{0x7F}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> rom(0x4000, 0);
    rom[0] = first;
    rom[4] = 0;
    rom[5] = 0xC0;
    CHECK_FALSE(is_cpc_rom(rom));
  }
  for (const std::uint16_t table :
       {std::uint16_t{0}, std::uint16_t{0xBFFF}, std::uint16_t{0xC000}, std::uint16_t{0xFFFF}}) {
    std::vector<std::uint8_t> rom(0x100, 0);
    rom[0] = 1;
    rom[4] = static_cast<std::uint8_t>(table);
    rom[5] = static_cast<std::uint8_t>(table >> 8);
    CHECK_FALSE(is_cpc_rom(rom));
    CHECK(cpc_rom_name(rom).empty());
  }
  CHECK(cpc_rom_name({}).empty());
  CHECK(cpc_rom_name(std::vector<std::uint8_t>(6, 0)).empty());
}

} // namespace vitrine::devices

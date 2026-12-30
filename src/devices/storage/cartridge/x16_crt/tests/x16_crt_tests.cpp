// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/x16_crt/x16_cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

namespace {

std::vector<std::uint8_t> make_x16() {
  std::vector<std::uint8_t> image(X16Cartridge::kBanks + 0x100);
  std::copy_n("CX16 CARTRIDGE\r\n", 17, image.begin());
  std::copy_n("01.00           ", 16, image.begin() + 17);
  std::copy_n("Test cartridge", 14, image.begin() + 0x20);
  image[0x100] = static_cast<std::uint8_t>(X16Cartridge::BankType::kRom);
  image[0x101] = static_cast<std::uint8_t>(X16Cartridge::BankType::kRam);
  image[0x102] = static_cast<std::uint8_t>(X16Cartridge::BankType::kFilledRam);
  image[0x103] = static_cast<std::uint8_t>(X16Cartridge::BankType::kBatteryRam);
  image[0x104] = static_cast<std::uint8_t>(X16Cartridge::BankType::kFilledBatteryRam);

  std::vector<std::uint8_t> rom(X16Cartridge::kBankSize);
  rom.front() = 0x12;
  rom.back() = 0x34;
  std::vector<std::uint8_t> filled(X16Cartridge::kBankSize, 0x56);
  std::vector<std::uint8_t> battery(X16Cartridge::kBankSize, 0x78);
  image.insert(image.end(), rom.begin(), rom.end());
  image.insert(image.end(), filled.begin(), filled.end());
  image.insert(image.end(), battery.begin(), battery.end());
  return image;
}

} // namespace

TEST_CASE("[x16_crt] Every bank type is read with or without file data", "[x16_crt]") {
  const std::vector<std::uint8_t> image = make_x16();
  REQUIRE(X16Cartridge::recognise(image));

  const X16Cartridge cartridge = X16Cartridge::read(image);
  CHECK(cartridge.title == "Test cartridge");
  CHECK(cartridge.banks[0].type == X16Cartridge::BankType::kRom);
  REQUIRE(cartridge.banks[0].data.size() == X16Cartridge::kBankSize);
  CHECK(cartridge.banks[0].data.front() == 0x12);
  CHECK(cartridge.banks[0].data.back() == 0x34);
  CHECK(cartridge.banks[1].type == X16Cartridge::BankType::kRam);
  CHECK(cartridge.banks[1].data.size() == X16Cartridge::kBankSize);
  CHECK(cartridge.banks[1].writable());
  CHECK(cartridge.banks[2].data.front() == 0x56);
  CHECK(cartridge.banks[3].battery());
  CHECK(cartridge.banks[3].data == std::vector<std::uint8_t>(X16Cartridge::kBankSize)); // nothing in it yet
  CHECK(cartridge.banks[4].battery());
  CHECK(cartridge.banks[4].data.front() == 0x78);
  CHECK_FALSE(cartridge.banks[0].writable());
}

TEST_CASE("[x16_crt] Writer output reads back and preserves battery state", "[x16_crt]") {
  X16Cartridge cartridge;
  cartridge.title = "Round trip";
  cartridge.author = "Tester";
  cartridge.copyright = "2026";
  cartridge.version = "1";
  cartridge.banks[0].type = X16Cartridge::BankType::kRom;
  cartridge.banks[0].data.resize(X16Cartridge::kBankSize, 0x11);
  cartridge.banks[3].type = X16Cartridge::BankType::kBatteryRam;
  cartridge.banks[3].data.resize(X16Cartridge::kBankSize, 0x22);

  const std::vector<std::uint8_t> image = cartridge.write();
  REQUIRE(X16Cartridge::recognise(image));
  const X16Cartridge reread = X16Cartridge::read(image);
  CHECK(reread.title == "Round trip");
  CHECK(reread.author == "Tester");
  CHECK(reread.banks[0].data.front() == 0x11);
  CHECK(reread.banks[3].type == X16Cartridge::BankType::kFilledBatteryRam);
  CHECK(reread.banks[3].data.back() == 0x22);
}

TEST_CASE("[x16_crt] bad marks, bank types and truncation are refused", "[x16_crt]") {
  CHECK_FALSE(X16Cartridge::recognise({}));
  std::vector<std::uint8_t> bad(480, 0);
  CHECK_FALSE(X16Cartridge::recognise(bad));
  CHECK_THROWS_AS(X16Cartridge::read(bad), std::runtime_error);

  std::vector<std::uint8_t> unknown = make_x16();
  unknown[0x100] = 6;
  CHECK_THROWS_AS(X16Cartridge::read(unknown), std::runtime_error);

  std::vector<std::uint8_t> cut = make_x16();
  cut.resize(cut.size() - 1);
  CHECK_THROWS_AS(X16Cartridge::read(cut), std::runtime_error);
  CHECK_THROWS_AS(X16Cartridge::read(std::vector<std::uint8_t>(479)), std::runtime_error);
}

TEST_CASE("[x16_crt] Every short prefix is refused or yields bounded banks", "[x16_crt][damage]") {
  const std::vector<std::uint8_t> image = make_x16();

  for (std::size_t length = 0; length <= 300; ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    INFO("CRT prefix length " << length);
    CHECK_FALSE(X16Cartridge::recognise(cut));
    CHECK_THROWS_AS(X16Cartridge::read(cut), std::runtime_error);
  }
}

TEST_CASE("[x16_crt] Header and bank data cuts are refused", "[x16_crt][damage]") {
  const std::vector<std::uint8_t> image = make_x16();
  const std::size_t heading = X16Cartridge::kBanks + 0x100;

  const std::vector<std::uint8_t> no_mark(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(heading - 1));
  CHECK_FALSE(X16Cartridge::recognise(no_mark));
  CHECK_THROWS_AS(X16Cartridge::read(no_mark), std::runtime_error);

  const std::vector<std::uint8_t> no_bank_data(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(heading));
  CHECK(X16Cartridge::recognise(no_bank_data));
  CHECK_THROWS_AS(X16Cartridge::read(no_bank_data), std::runtime_error);

  const std::vector<std::uint8_t> half_bank(
      image.begin(), image.begin() + static_cast<std::ptrdiff_t>(heading + X16Cartridge::kBankSize / 2));
  CHECK_THROWS_AS(X16Cartridge::read(half_bank), std::runtime_error);

  const std::vector<std::uint8_t> final_byte(image.begin(), image.end() - 1);
  CHECK_THROWS_AS(X16Cartridge::read(final_byte), std::runtime_error);
}

TEST_CASE("[x16_crt] Empty all zero and all FF files are unrecognised", "[x16_crt][damage]") {
  CHECK_FALSE(X16Cartridge::recognise({}));
  CHECK_THROWS_AS(X16Cartridge::read({}), std::runtime_error);

  const std::vector<std::uint8_t> zeroes(480, 0);
  CHECK_FALSE(X16Cartridge::recognise(zeroes));
  CHECK_THROWS_AS(X16Cartridge::read(zeroes), std::runtime_error);

  const std::vector<std::uint8_t> ff(480, 0xff);
  CHECK_FALSE(X16Cartridge::recognise(ff));
  CHECK_THROWS_AS(X16Cartridge::read(ff), std::runtime_error);
}

TEST_CASE("[x16_crt] Bank type 0 and maximum unknown values are bounded", "[x16_crt][damage]") {
  std::vector<std::uint8_t> image(480);
  std::copy_n("CX16 CARTRIDGE\r\n", 17, image.begin());
  std::copy_n("01.00           ", 16, image.begin() + 17);

  image[0x100] = 0;
  const X16Cartridge none = X16Cartridge::read(image);
  CHECK(none.banks.size() == X16Cartridge::kBanks);
  CHECK(none.banks[0].type == X16Cartridge::BankType::kNone);
  CHECK(none.banks[0].data.empty());

  for (const std::uint8_t bank_type : {std::uint8_t{6}, std::uint8_t{255}}) {
    image[0x100] = bank_type;
    INFO("Bank type " << static_cast<unsigned int>(bank_type));
    CHECK_THROWS_AS(X16Cartridge::read(image), std::runtime_error);
  }
}

} // namespace vitrine::devices

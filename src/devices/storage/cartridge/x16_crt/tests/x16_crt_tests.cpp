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

} // namespace vitrine::devices

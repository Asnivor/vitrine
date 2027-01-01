// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/x16_crt/x16_cartridge.h"
#include "host/state/codec.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

std::string fact(const media::Medium& m, std::string_view name) {
  const auto it = std::ranges::find(m.facts, name, &media::Fact::name);
  return it != m.facts.end() ? it->value : "";
}

Bytes part(const media::Medium& m, std::string_view name) {
  if (m.volumes.empty() || m.volumes[0].files == nullptr) {
    return {};
  }
  for (const auto& e : m.volumes[0].files->list()) {
    if (e.name == name) {
      return m.volumes[0].files->read(e).bytes;
    }
  }
  return {};
}

media::Medium open(const Bytes& image, const std::string& name, std::string_view format) {
  auto m = media::open_medium(image, name);
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == format);
  CHECK(m.format()->kind == media::Kind::Cartridge);
  return m;
}

void text(Bytes& image, std::size_t at, std::string_view s) {
  std::ranges::copy(s, image.begin() + static_cast<std::ptrdiff_t>(at));
}

Bytes crt(std::string_view mark, std::uint8_t type) {
  Bytes image(0x40);
  text(image, 0, mark);
  image[0x13] = 0x40;
  image[0x17] = type;
  image[0x19] = 1;
  text(image, 0x20, "A GAME");
  for (std::uint8_t bank = 0; bank < 2; ++bank) {
    Bytes chip{'C', 'H', 'I', 'P', 0, 0, 0x20, 0x10, 0, 0, 0, bank, 0x80, 0, 0x20, 0};
    chip.insert(chip.end(), 0x2000, static_cast<std::uint8_t>(bank + 7));
    image.insert(image.end(), chip.begin(), chip.end());
  }
  return image;
}

} // namespace

TEST_CASE("Media: a CRT shows its hardware and each chip", "[media][cartridge]") {
  const auto image = crt("C64 CARTRIDGE   ", 5);
  const auto m = open(image, "game.crt", "crt");
  CHECK(m.problem.empty());
  CHECK(fact(m, "name") == "A GAME");
  CHECK(fact(m, "machine") == "C64");
  CHECK(fact(m, "hardware") == "Ocean (5)");
  CHECK(fact(m, "EXROM") == "low");
  CHECK(fact(m, "GAME") == "high");
  CHECK(part(m, "bank-01-8000.bin") == Bytes(0x2000, 8));

  CHECK(fact(open(crt("VIC20 CARTRIDGE ", 1), "game.crt", "crt"), "hardware") == "Mega-Cart (1)");
  CHECK_FALSE(open({image.begin(), image.end() - 1}, "game.crt", "crt").problem.empty());
}

TEST_CASE("Media: a CAR shows its board, and that its sum is right", "[media][cartridge]") {
  Bytes image{'C', 'A', 'R', 'T', 0, 0, 0, 1, 0, 0, 0x40, 0, 0, 0, 0, 0};
  image.insert(image.end(), 0x2000, 2);
  const auto m = open(image, "game.car", "car");
  CHECK(fact(m, "hardware") == "Standard 8K (1)");
  CHECK(m.problem.empty());
  CHECK(part(m, "rom.bin") == Bytes(0x2000, 2));
  image.back() = 3;
  CHECK_FALSE(open(image, "game.car", "car").problem.empty());
}

TEST_CASE("Media: an Amstrad Plus's CPR shows its banks", "[media][cartridge]") {
  Bytes image{'R', 'I', 'F', 'F', 0x10, 0x40, 0, 0, 'A', 'M', 'S', '!', 'c', 'b', '0', '0', 0, 0x40, 0, 0};
  image.insert(image.end(), 0x4000, 9);
  const auto m = open(image, "game.cpr", "cpr");
  CHECK(fact(m, "banks") == "1 of 16K");
  CHECK(part(m, "bank-00.bin") == Bytes(0x4000, 9));
}

TEST_CASE("Media: a Timex's DCK shows what is where", "[media][cartridge]") {
  Bytes image{0, 0, 0, 0, 0, 2, 1, 0, 0};
  image.insert(image.end(), 0x2000, 6);
  const auto m = open(image, "game.dck", "dck");
  CHECK(part(m, "dock-8000.bin") == Bytes(0x2000, 6));
  CHECK(fact(m, "empty RAM") == "8K");
}

TEST_CASE("Media: a PCjr's JRC shows its ROM and where it goes", "[media][cartridge]") {
  Bytes image(512);
  std::ranges::copy(std::string_view("PCjr Cartridge image file"), image.begin());
  image[0x1CF] = 0xD0;
  image.insert(image.end(), 0x8000, 7);
  const auto m = open(image, "game.jrc", "jrc");
  CHECK(part(m, "rom.bin") == Bytes(0x8000, 7));
  CHECK(fact(m, "address") == "&D0000");
}

TEST_CASE("Media: a TI-99's RPK is a cartridge, not a zip", "[media][cartridge]") {
  const std::string_view layout =
      R"(<romset><resources><rom id="g" file="game.g"/><rom id="c" file="game.c"/></resources>
<configuration><pcb type="standard"><socket id="grom_socket" uses="g"/><socket id="rom_socket" uses="c"/></pcb>
</configuration></romset>)";
  host::ZipWriter zip;
  const Bytes grom(0x1800, 1), rom(0x2000, 2);
  zip.add("layout.xml", std::as_bytes(std::span(layout)), true);
  zip.add("game.g", std::as_bytes(std::span(grom)), true);
  zip.add("game.c", std::as_bytes(std::span(rom)), true);
  const auto made = zip.finish();
  const auto* from = reinterpret_cast<const std::uint8_t*>(made.data());
  const auto m = open({from, from + made.size()}, "game.rpk", "rpk");
  CHECK(fact(m, "hardware") == "standard");
  CHECK(part(m, "grom.bin") == grom);
  CHECK(part(m, "rom.bin") == rom);
}

TEST_CASE("Media: a Commander X16 CRT lists all its banks", "[media][cartridge]") {
  devices::X16Cartridge cartridge;
  cartridge.title = "A GAME";
  cartridge.author = "A MAKER";
  cartridge.copyright = "2026";
  cartridge.version = "1.0";
  cartridge.banks[0] = {devices::X16Cartridge::BankType::kRom,
                        std::vector<std::uint8_t>(devices::X16Cartridge::kBankSize, 1)};
  cartridge.banks[2] = {devices::X16Cartridge::BankType::kRam,
                        std::vector<std::uint8_t>(devices::X16Cartridge::kBankSize, 2)};
  const auto image = cartridge.write();
  const auto m = open(image, "game.crt", "x16crt");
  CHECK(fact(m, "title") == "A GAME");
  CHECK(fact(m, "author") == "A MAKER");
  CHECK(fact(m, "copyright") == "2026");
  CHECK(fact(m, "version") == "1.0");
  CHECK(fact(m, "banks") == "2 of 224 held");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files != nullptr);
  const auto banks = m.volumes[0].files->list();
  REQUIRE(banks.size() == devices::X16Cartridge::kBanks);
  CHECK(banks[0].name == "bank-000.bin");
  CHECK(banks[0].kind == "ROM");
  CHECK(banks[0].size == devices::X16Cartridge::kBankSize);
  CHECK(banks[1].kind == "none");
  CHECK(banks[1].size == 0);
  CHECK(banks[2].kind == "RAM");
  CHECK(banks[2].size == devices::X16Cartridge::kBankSize);
  CHECK(part(m, "bank-000.bin").size() == devices::X16Cartridge::kBankSize);
  CHECK(part(m, "bank-002.bin").size() == devices::X16Cartridge::kBankSize);
}

TEST_CASE("Media: a Commander X16 CRT names the cartridge and its battery RAM", "[media][cartridge]") {
  devices::X16Cartridge cartridge;
  cartridge.title = "BATTERY GAME";
  cartridge.author = "A MAKER";
  cartridge.banks[3] = {devices::X16Cartridge::BankType::kBatteryRam,
                        std::vector<std::uint8_t>(devices::X16Cartridge::kBankSize, 0x22)};
  const auto m = open(cartridge.write(), "battery.crt", "x16crt");
  CHECK(fact(m, "title") == "BATTERY GAME");
  CHECK(fact(m, "author") == "A MAKER");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files != nullptr);
  const auto banks = m.volumes[0].files->list();
  REQUIRE(banks.size() == devices::X16Cartridge::kBanks);
  CHECK(banks[3].kind == "battery RAM");
  CHECK(banks[3].size == devices::X16Cartridge::kBankSize);
  CHECK(part(m, "bank-003.bin").size() == devices::X16Cartridge::kBankSize);
}

TEST_CASE("Media: ROMs are known by what their machine looks for", "[media][cartridge]") {
  SECTION("MSX") {
    Bytes image(0x4000);
    text(image, 0, "AB");
    image[2] = 0x10;
    image[3] = 0x40;
    CHECK(fact(open(image, "game.rom", "msxrom"), "starts at") == "&4010");
  }
  SECTION("ColecoVision") {
    Bytes image(0x2000);
    image[0] = 0xAA;
    image[1] = 0x55;
    image[11] = 0x80;
    text(image, 0x24, "PRESENTS A/GAME/1983");
    CHECK(fact(open(image, "game.col", "colrom"), "title") == "GAME / PRESENTS A");
  }
  SECTION("C64") {
    Bytes image(0x2000);
    const Bytes mark{0xC3, 0xC2, 0xCD, 0x38, 0x30};
    std::ranges::copy(mark, image.begin() + 4);
    CHECK(fact(open(image, "game.bin", "cbmrom"), "starts by itself on") == "C64, C128");
  }
  SECTION("BBC Micro") {
    Bytes image(0x4000);
    image[6] = 0x82;
    image[7] = 19;
    text(image, 9, "A ROM");
    text(image, 15, "1.2");
    text(image, 20, "(C)1985 Someone");
    const auto m = open(image, "a.rom", "bbcrom");
    CHECK(fact(m, "title") == "A ROM");
    CHECK(fact(m, "version") == "1.2");
    CHECK(fact(m, "copyright") == "(C)1985 Someone");
  }
  SECTION("QL") {
    Bytes image(0x4000);
    image[0] = 0x4A;
    image[1] = 0xFB;
    image[3] = 1;
    image[9] = 7;
    text(image, 10, "Toolkit");
    CHECK(fact(open(image, "a.rom", "qlrom"), "title") == "Toolkit");
  }
}

TEST_CASE("Media: a ROM that says nothing shows its size, its sums and who takes it", "[media][cartridge]") {
  const auto m = open(Bytes(0x2000), "a.cv", "rom");
  CHECK(m.matches.front().certainty == media::Certainty::Name);
  CHECK(fact(m, "size") == "8K");
  CHECK(fact(m, "CRC-32") == "d8f49994");
  CHECK(fact(m, "SHA-1").size() == 40);
  CHECK(fact(m, "fits") == "CreatiVision, Laser 2001");
  CHECK(part(m, "rom.bin").size() == 0x2000);
}

} // namespace vitrine

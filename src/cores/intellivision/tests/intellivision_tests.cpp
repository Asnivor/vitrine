// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/intellivision/cartridge.h"
#include "cores/intellivision/controls.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::intellivision::Cartridge;
using cores::intellivision::HandControllers;
using cores::intellivision::Pages;
using cores::testing::TestMachine;
using Bytes = std::vector<std::uint8_t>;

const std::filesystem::path kGames = cores::testing::kLocalData / "intv/unpacked";

// So many words, each with its own number.
Bytes numbered(std::size_t words, unsigned first = 0) {
  Bytes out;
  for (std::size_t word = 0; word < words; ++word) {
    const unsigned value = first + static_cast<unsigned>(word);
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
  }
  return out;
}
Bytes text(std::string_view letters) { return {letters.begin(), letters.end()}; }

// The cards of the screen as text, where they are the graphics ROM's.
std::string screen(TestMachine& machine) {
  constexpr int kCards = 240;
  std::string out;
  for (int card = 0; card < kCards; ++card) {
    const auto at = static_cast<std::uint16_t>(2 * card);
    const auto next = static_cast<std::uint16_t>(at + 1);
    const auto word = static_cast<unsigned>((machine.peek(at, "RAM") << 8) | machine.peek(next, "RAM"));
    // the first 64 shapes: with two colours to a card, the bits above belong to the background
    const unsigned shape = (word >> 3) & 0x3F;
    const bool own = (word & 0x800) != 0; // out of the graphics RAM
    out += own ? '#' : static_cast<char>(' ' + shape);
  }
  return out;
}
bool shows(TestMachine& machine, std::string_view words) { return screen(machine).find(words) != std::string::npos; }

} // namespace

TEST_CASE("Intellivision: where a plain cartridge goes", "[intellivision]") {
  Pages pages;
  Cartridge cartridge;
  CHECK_FALSE(cartridge.reads(0x5000, pages));
  const Bytes rom = numbered(0x3000);
  Cartridge::check(rom);
  cartridge.insert(rom);
  CHECK(cartridge.read(0x5000, pages) == 0x0000);
  CHECK(cartridge.read(0x6FFF, pages) == 0x1FFF);
  CHECK_FALSE(cartridge.reads(0x7000, pages));
  CHECK(cartridge.read(0xD123, pages) == 0x2123);
  CHECK_FALSE(cartridge.reads(0xE000, pages));
  cartridge.write(0x5000, 0x55);
  CHECK(cartridge.read(0x5000, pages) == 0x0000);
  cartridge.remove();
  CHECK_FALSE(cartridge.reads(0x5000, pages));

  CHECK_THROWS_AS(Cartridge::check(Bytes{}), std::runtime_error);
  CHECK_THROWS_AS(Cartridge::check(Bytes(0x1001)), std::runtime_error);
}

TEST_CASE("Intellivision: a .cfg says where, with memory and pages", "[intellivision]") {
  const Bytes rom = numbered(0x4000);
  const Bytes map =
      text("; made by hand\r\n[mapping]\r\n$0000 - $0FFF = $5000\r\n$1000 - $1FFF = $F000 PAGE 0\r\n"
           "$2000 - $2FFF = $F000 PAGE 1\r\n[memattr]\r\n$8000 - $80FF = RAM 8\r\n$9000 - $97FF = RAM 16\r\n");
  const std::vector<emu::NamedFile> files = {{"game.bin", rom}, {"game.cfg", map}};
  const auto image = Cartridge::merge(files);
  REQUIRE(image.has_value());
  Cartridge::check(*image);
  Pages pages;
  Cartridge cartridge;
  cartridge.insert(*image);
  CHECK(cartridge.read(0x5010, pages) == 0x0010);
  CHECK(cartridge.read(0xF010, pages) == 0x1010);
  pages.write(0xFFFF, 0xFA51);
  CHECK(cartridge.read(0xF010, pages) == 0x2010);
  pages.write(0xFFFF, 0x1A50); // the segment's number is wrong
  CHECK(cartridge.read(0xF010, pages) == 0x2010);
  cartridge.write(0x8001, 0x1234);
  cartridge.write(0x9001, 0x1234);
  CHECK(cartridge.read(0x8001, pages) == 0x34);
  CHECK(cartridge.read(0x9001, pages) == 0x1234);
}

TEST_CASE("Intellivision: files named by their addresses are one cartridge", "[intellivision]") {
  const Bytes lower = numbered(0x2000);
  const Bytes upper = numbered(0x1000, 0x8000);
  const Bytes other = numbered(0x2000, 0x4000);
  const std::vector<emu::NamedFile> set = {{"a game.d0", upper}, {"a game.50", lower}, {"older/a game.50", other}};
  const auto image = Cartridge::merge(set);
  REQUIRE(image.has_value());
  Pages pages;
  Cartridge cartridge;
  cartridge.insert(*image);
  CHECK(cartridge.read(0x5001, pages) == 0x0001);
  CHECK(cartridge.read(0xD001, pages) == 0x8001);

  const std::vector<emu::NamedFile> two_games = {{"one.50", lower}, {"two.50", other}};
  CHECK_FALSE(Cartridge::merge(two_games).has_value());
  const std::vector<emu::NamedFile> alone = {{"game.bin", lower}};
  CHECK_FALSE(Cartridge::merge(alone).has_value());
}

TEST_CASE("Intellivision: the disc has sixteen directions", "[intellivision]") {
  constexpr std::int32_t kFull = 1000;
  CHECK(HandControllers::direction(0, -kFull) == 0);
  CHECK(HandControllers::direction(kFull, -kFull) == 2);
  CHECK(HandControllers::direction(kFull, 0) == 4);
  CHECK(HandControllers::direction(0, kFull) == 8);
  CHECK(HandControllers::direction(-kFull, 0) == 12);
  CHECK(HandControllers::direction(400, -kFull) == 1);
  CHECK(HandControllers::direction(-400, -kFull) == 15);
}

TEST_CASE("Intellivision: Astrosmash begins on each console (real ROMs)", "[intellivision]") {
  for (const char* model : {"intv", "sears", "intv2", "ecs"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("intellivision", model);
      machine.insert_file("cartridge", kGames / "astrosms.int");
      machine.run(200);
      if (std::string_view(model) == "ecs") { // the computer's title and menu come first
        machine.press({"P1 Down"}, 10, 200);
        CHECK(shows(machine, "CARTRIDGE"));
        machine.press({"P1 2"}, 10, 20);
        machine.press({"P1 Enter"}, 10, 200);
      }
      CHECK(shows(machine, "ASTROSMASH!"));
      machine.press({"P1 Down"}, 10, 150);
      CHECK_FALSE(shows(machine, "ASTROSMASH!"));
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("Intellivision: cartridges with maps of their own (local)", "[intellivision]") {
  for (const char* name : {"atlantis.int", "hvrforce.int", "worldcup.int", "pinball.int", "tronss.int"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("intellivision", "intv");
      machine.run(120);
      const auto empty = machine.picture();
      machine.insert_file("cartridge", kGames / name);
      machine.run(300);
      CHECK(machine.rows_changed(empty) > 40);
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("Intellivision: the computer's menu and BASIC (real ROMs)", "[intellivision]") {
  TestMachine machine("intellivision", "ecs");
  machine.run(200);
  CHECK(shows(machine, "ECS"));
  machine.press({"P1 Down"}, 10, 200);
  const auto menu = machine.picture();
  machine.press({"P1 Enter"}, 10, 300);
  CHECK(machine.rows_changed(menu) > 20);
  const auto basic = machine.picture();
  for (const char* key : {"Key P", "Key R", "Key I", "Key N", "Key T"}) {
    machine.press({key}, 6, 10);
  }
  CHECK(machine.rows_changed(basic) >= 7);
}

TEST_CASE("Intellivision: a computer's cartridge asks for the computer (local)", "[intellivision]") {
  TestMachine machine("intellivision", "intv");
  try {
    machine.insert_file("cartridge", kGames / "ecs-mindstrk.int");
    FAIL("it was taken");
  } catch (const emu::MediaNeedsConfig& need) {
    CHECK(need.preset() == "ecs");
  }
  for (const char* name : {"ecs-mindstrk.int", "ecs-wsmlbase.int"}) {
    TestMachine computer("intellivision", "ecs", {{"intellivoice", true}});
    computer.insert_file("cartridge", kGames / name);
    computer.run(300);
    CHECK(computer.lit_pixels() > 500);
  }
}

TEST_CASE("Intellivision: a game replays from a state (local)", "[intellivision][determinism]") {
  const auto keys = [](int frame) {
    return frame % 50 < 10   ? std::vector<std::string>{"P1 Right", "P1 Top Action"}
           : frame % 50 < 25 ? std::vector<std::string>{"P1 Left"}
                             : std::vector<std::string>{};
  };
  SECTION("the console") {
    TestMachine machine("intellivision", "intv");
    machine.insert_file("cartridge", kGames / "astrosms.int");
    cores::testing::check_replay(machine, 600, keys);
  }
  SECTION("the computer and the Intellivoice") {
    TestMachine machine("intellivision", "ecs", {{"intellivoice", true}});
    machine.insert_file("cartridge", kGames / "b17bomb.int");
    cores::testing::check_replay(machine, 600, keys);
  }
}

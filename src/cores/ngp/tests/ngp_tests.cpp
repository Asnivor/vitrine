// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Neo Geo Pockets with their own program and cartridges (local). Our own program for them is in tests/roms/ngp.

#include "cores/ngp/cartridge.h"
#include "cores/shared/tests/test_machine.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace vitrine;
using cores::ngp::Cartridge;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kOurs = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/ngp/cartridge.ngp";
const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/ngp";

std::vector<std::uint8_t> header(std::size_t size, std::string_view title = "") {
  constexpr std::string_view kLicence = "COPYRIGHT BY SNK CORPORATION";
  std::vector<std::uint8_t> image(size, 0x11);
  std::copy(kLicence.begin(), kLicence.end(), image.begin());
  std::copy(title.begin(), title.end(), image.begin() + 0x24);
  return image;
}

void command(Cartridge& cartridge, int chip, std::uint8_t value) {
  cartridge.write(chip, 0x5555, 0xAA);
  cartridge.write(chip, 0x2AAA, 0x55);
  cartridge.write(chip, 0x5555, value);
}

} // namespace

TEST_CASE("Neo Geo Pocket cartridge: its chips", "[ngp]") {
  Cartridge cartridge;
  auto image = header(0x210000);
  image[0x200010] = 0x77;
  cartridge.insert(image);
  cartridge.power_on();
  CHECK(cartridge.read(0, 0x10) != 0x77);
  CHECK(cartridge.read(1, 0x10) == 0x77);
  cartridge.remove();
  CHECK_FALSE(cartridge.present());
  CHECK_THROWS_AS(Cartridge::check(std::vector<std::uint8_t>(16)), std::runtime_error);
}

TEST_CASE("Neo Geo Pocket cartridge: a state holds what a game has written", "[ngp]") {
  Cartridge cartridge;
  cartridge.insert(header(0x80000));
  cartridge.power_on();
  const std::uint8_t before = cartridge.look(0, 0x7C010);
  std::vector<std::byte> untouched;
  auto first = emu::StateArchive::writer(untouched);
  cartridge.sync_state(first);
  command(cartridge, 0, 0xA0);
  cartridge.write(0, 0x7C010, 0x01);
  REQUIRE(cartridge.look(0, 0x7C010) == (before & 0x01));
  std::vector<std::byte> written;
  auto second = emu::StateArchive::writer(written);
  cartridge.sync_state(second);
  CHECK(written.size() >= untouched.size() + 0x10000); // one block and its length
  CHECK(written.size() < untouched.size() + 0x10100);

  auto back = emu::StateArchive::reader(untouched);
  cartridge.sync_state(back);
  CHECK(cartridge.look(0, 0x7C010) == before);
  auto forth = emu::StateArchive::reader(written);
  cartridge.sync_state(forth);
  CHECK(cartridge.look(0, 0x7C010) == (before & 0x01));
}

TEST_CASE("Neo Geo Pocket: the same after going back to a state", "[ngp][determinism]") {
  for (const std::string model : {"mono", "color"}) {
    TestMachine machine("ngp", model);
    machine.insert_file("cartridge", kOurs);
    cores::testing::check_replay(machine, 300, [](int frame) {
      return frame % 20 < 8 ? std::vector<std::string>{"P1 A", "P1 Up"} : std::vector<std::string>{"P1 Left"};
    });
  }
}

TEST_CASE("Neo Geo Pocket: the console comes on by itself", "[ngp]") {
  for (const std::string model : {"mono", "color"}) {
    TestMachine machine("ngp", model);
    machine.run(60);
    const auto before = machine.picture();
    machine.run(600);
    CHECK(machine.rows_changed(before) > 8);
  }
}

TEST_CASE("Neo Geo Pocket: the console asks only if it is to", "[ngp]") {
  TestMachine told("ngp", "color");
  TestMachine asks("ngp", "color", {{"language", std::string("ask")}});
  told.run(1200); // no cartridge: its own menu
  asks.run(1200);
  CHECK(told.rows_changed(asks.picture()) > 8);
  constexpr std::uint16_t kLanguage = 0x2F87, kAsks = 0x2F83, kColours = 0x2F91;
  CHECK(told.peek(kLanguage, "RAM") == 1);
  CHECK((told.peek(kAsks, "RAM") & 0x10) == 0);
  CHECK((asks.peek(kAsks, "RAM") & 0x10) != 0);
  // Games look here for a console with colours, and only a first start writes it.
  CHECK(told.peek(kColours, "RAM") == 0x10);
  CHECK(asks.peek(kColours, "RAM") == 0x10);
}

TEST_CASE("Neo Geo Pocket: the battery setting reaches the status port", "[ngp][local]") {
  TestMachine full("ngp", "color");
  TestMachine weak("ngp", "color", {{"battery", std::string("low")}});
  full.run(1);
  weak.run(1);
  CHECK((full.peek(0xB1) & 0x02) != 0);
  CHECK((weak.peek(0xB1) & 0x02) == 0);
  full.run(300);
  weak.run(300);
  CHECK(weak.rows_changed(full.picture()) > 4);
}

// The cartridges are shared out among some tests, which can run side by side.
static void play_cartridges(int part) {
  constexpr int kParts = 6;
  std::error_code none;
  int number = 0;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(kCartridges, none)) {
    const std::string extension = entry.path().extension().string();
    if (extension != ".bin" && extension != ".ngp" && extension != ".ngc") {
      continue;
    }
    if (number++ % kParts != part) {
      continue;
    }
    DYNAMIC_SECTION(entry.path().parent_path().filename().string()) {
      TestMachine machine("ngp", "color");
      machine.insert_file("cartridge", entry.path());
      machine.run(900);
      const auto before = machine.picture();
      for (int press = 0; press < 8; ++press) {
        machine.press({"P1 A"}, 10, 80);
        machine.press({"P1 Option"}, 10, 80);
      }
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Neo Geo Pocket: the cartridges start and take their keys (1 of 6)", "[ngp]") { play_cartridges(0); }
TEST_CASE("Neo Geo Pocket: the cartridges start and take their keys (2 of 6)", "[ngp]") { play_cartridges(1); }
TEST_CASE("Neo Geo Pocket: the cartridges start and take their keys (3 of 6)", "[ngp]") { play_cartridges(2); }
TEST_CASE("Neo Geo Pocket: the cartridges start and take their keys (4 of 6)", "[ngp]") { play_cartridges(3); }
TEST_CASE("Neo Geo Pocket: the cartridges start and take their keys (5 of 6)", "[ngp]") { play_cartridges(4); }
TEST_CASE("Neo Geo Pocket: the cartridges start and take their keys (6 of 6)", "[ngp]") { play_cartridges(5); }

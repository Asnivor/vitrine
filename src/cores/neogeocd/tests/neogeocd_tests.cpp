// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Neo Geo CD's drive by itself, and discs with the console's own ROMs (local). Its test ROM and disc are in
// tests/roms/neogeocd.

#include "cores/neogeocd/drive.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::neogeocd::Drive;
using cores::testing::TestMachine;
using devices::optical::CdImage;

namespace {

const std::filesystem::path kDiscs = cores::testing::kLocalData / "consoles/neocd";
constexpr const char* kPuzzle = "Puzzle Bobble ~ Bust-A-Move (Japan) (En,Ja).chd";

Drive::Nibbles checked(Drive::Nibbles nibbles) {
  nibbles[9] = static_cast<std::uint8_t>(~std::accumulate(nibbles.begin(), nibbles.end() - 1, 5) & 0xF);
  return nibbles;
}

// What the drive says after a command.
Drive::Nibbles ask(Drive& drive, const Drive::Nibbles& nibbles) {
  drive.command(checked(nibbles));
  CHECK(checked(drive.status()) == drive.status());
  return drive.status();
}

void wait(Drive& drive, int ticks) {
  for (int tick = 0; tick < ticks; ++tick) {
    drive.tick();
  }
}

CdImage disc(std::size_t sectors) { return CdImage::from_iso(std::vector<std::uint8_t>(sectors * 2048)); }

} // namespace

TEST_CASE("Neo Geo CD's drive: it reads the contents, and says what they are", "[neogeocd]") {
  const CdImage image = disc(600);
  Drive drive;
  drive.insert(&image, false);
  drive.power_on();
  CHECK(ask(drive, {2, 0, 0, 4})[0] == 0);
  wait(drive, 150);
  CHECK(ask(drive, {2, 0, 0, 4}) == checked({9, 4, 0, 1, 0, 1, 0, 0, 0}));
  CHECK(ask(drive, {2, 0, 0, 3}) == checked({9, 3, 0, 0, 1, 0, 0, 0, 0})); // 00:10:00
  CHECK(ask(drive, {2, 0, 0, 5, 0, 1}) == checked({9, 5, 0, 0, 0, 2, 8, 0, 1}));

  // A command whose sum is wrong is left out.
  drive.command({1, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  CHECK(drive.status()[0] == 9);
}

TEST_CASE("Neo Geo CD's drive: it plays from a time, with an index for each four seconds", "[neogeocd]") {
  const CdImage image = disc(2000);
  Drive drive;
  drive.insert(&image, false);
  drive.power_on();
  wait(drive, 150);
  ask(drive, {2, 0, 0, 4});
  CHECK(ask(drive, {3, 0, 0, 0, 1, 1, 0, 0})[0] == 2); // 00:11:00
  int ticks = 0;
  while (!drive.has_sector() && ticks < 300) {
    drive.tick();
    ++ticks;
  }
  REQUIRE(drive.has_sector());
  CHECK(ticks > 5);
  CHECK(drive.sector()[13] == 0x11);
  CHECK(drive.sector()[14] == 0x00);
  CHECK(ask(drive, {2, 0, 0, 2}) == checked({1, 2, 0, 1, 0, 3, 0, 0, 4}));
  CHECK(ask(drive, {6})[0] == 4);
  drive.tick();
  CHECK_FALSE(drive.has_sector());
  CHECK(ask(drive, {7})[0] == 1);
  drive.tick();
  CHECK(drive.has_sector());
  wait(drive, 2000);
  CHECK(ask(drive, {2, 0, 0, 6})[0] == 12);
  CHECK(ask(drive, {1})[0] == 0);
}

TEST_CASE("Neo Geo CD's drive: another disc goes in through the open lid", "[neogeocd]") {
  const CdImage image = disc(600);
  Drive drive;
  drive.insert(&image, false);
  drive.power_on();
  wait(drive, 150);
  drive.insert(nullptr, false);
  CHECK(drive.open());
  CHECK(ask(drive, {3, 0, 0, 0, 0, 2})[0] == 14);
  wait(drive, 300);
  CHECK_FALSE(drive.open());
  CHECK(ask(drive, {2, 0, 0, 4})[0] == 11);
  drive.insert(&image, false);
  wait(drive, 300);
  CHECK(ask(drive, {2, 0, 0, 4})[0] == 9);
  CHECK(ask(drive, {13})[0] == 14);
  wait(drive, 300);
  CHECK(drive.open());
  CHECK(ask(drive, {12})[0] == 0);
}

TEST_CASE("Neo Geo CD: a disc starts in each model (local)", "[neogeocd]") {
  for (const char* const model : {"top", "front", "cdz"}) {
    INFO(model);
    TestMachine machine("neogeocd", model);
    machine.insert_file("cdrom", kDiscs / kPuzzle);
    if (std::string_view(model) != "cdz") { // the others' player waits for Start
      machine.run(950);
      machine.press({"P1 Start"}, 10, 0);
    }
    CHECK(machine.run_until([&] { return machine.peek(0x100, "RAM") == 'N'; }, 4000)); // the program's header
  }
}

TEST_CASE("Neo Geo CD: a state goes on as the game did (local)", "[neogeocd]") {
  TestMachine machine("neogeocd", "cdz");
  machine.insert_file("cdrom", kDiscs / kPuzzle);
  machine.run(900);
  check_replay(machine, 300, [](int frame) {
    return frame % 40 < 4 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{};
  });
}

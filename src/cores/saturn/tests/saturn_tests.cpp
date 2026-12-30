// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Saturn with its BIOS and discs (local).

#include "cores/saturn/cartridge.h"
#include "cores/saturn/follower.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::saturn::Cartridge;
using cores::saturn::Follower;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDiscs = cores::testing::kLocalData / "consoles/saturn";

} // namespace

TEST_CASE("Saturn: a clock follows the processors' without losing any", "[saturn]") {
  Follower clock(3, 7);
  clock.run_to(5);
  CHECK(clock.now() == 2);
  CHECK(clock.moment(3) == 7);
  clock.run_to(6);
  CHECK(clock.now() == 2);
  clock.run_to(7);
  CHECK(clock.now() == 3);
  clock.run_to(7'000'007);
  CHECK(clock.now() == 3'000'003);
  CHECK(clock.moment(Follower::kNever) == Follower::kNever);
}

TEST_CASE("Saturn: what is in the slot says what it is", "[saturn]") {
  constexpr std::uint32_t kName = 0x4FFFFFE;
  Cartridge cartridge;
  CHECK((cartridge.read(kName) & 0xFF) == 0xFF);
  cartridge.insert(Cartridge::Kind::Backup);
  CHECK((cartridge.read(kName) & 0xFF) == 0x21);
  cartridge.insert(Cartridge::Kind::Memory1M);
  CHECK((cartridge.read(kName) & 0xFF) == 0x5A);
  cartridge.insert(Cartridge::Kind::Memory4M);
  CHECK((cartridge.read(kName) & 0xFF) == 0x5C);
  cartridge.write(0x2400000, 0x1234, 0xFFFF);
  cartridge.write(0x2600002, 0x5678, 0xFF00);
  CHECK(cartridge.read(0x2400000) == 0x1234);
  CHECK((cartridge.read(0x2600002) & 0xFF00) == 0x5600);
}

TEST_CASE("Saturn: the same after going back to a state (local)", "[saturn][determinism]") {
  for (const std::string model : {"us", "eu"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("saturn", model, {{"port2", "mouse"}});
      cores::testing::check_replay(machine, 400, [](int frame) {
        return frame % 30 < 6 ? std::vector<std::string>{"P1 A", "P1 Right", "P2 Mouse Left"}
                              : std::vector<std::string>{};
      });
    }
  }
}

// The whole state of a game, with the recompiler and without
TEST_CASE("Saturn: the recompiler does what the interpreter does (local)", "[saturn][recompiler]") {
  const auto disc = kDiscs / "Virtua Fighter 2 (USA) (RE).chd";
  if (!std::filesystem::exists(disc)) {
    SKIP("Missing local Saturn discs");
  }
  TestMachine quick("saturn", "us"), right("saturn", "us");
  emu::SettingsValues settings(right.session().factory().settings_schema());
  settings.set("recompiler", false);
  right.session().core().put_settings(settings);
  for (TestMachine* machine : {&quick, &right}) {
    machine->insert_file("cdrom", disc);
  }
  constexpr int kFrames = 1200, kStep = 60;
  for (int frame = 0; frame < kFrames; frame += kStep) {
    INFO("frame " << frame);
    quick.run(kStep);
    right.run(kStep);
    REQUIRE((quick.session().save_state() == right.session().save_state()));
  }
}

TEST_CASE("Saturn: the discs start (local)", "[saturn]") {
  for (const std::string name : {"Virtua Fighter (USA)", "Guardian Heroes (USA)"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("saturn", "us");
      machine.insert_file("cdrom", kDiscs / (name + ".chd"));
      int most = 0;
      for (int second = 0; second < 40; ++second) {
        machine.press({"P1 Start"}, 6, 54);
        most = std::max(most, machine.lit_pixels());
      }
      CHECK(most > 10'000);
    }
  }
}

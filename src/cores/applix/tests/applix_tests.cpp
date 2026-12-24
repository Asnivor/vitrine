// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Applix 1616: every ROM starts, the disk card loads the system from a disk, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisk = cores::testing::kLocalData / "oddities/software/applix_flop/applix_001.raw";

} // namespace

TEST_CASE("Applix: every system ROM starts (local)", "[applix]") {
  for (const char* rom : {"4.5a", "4.4a", "4.3a", "4.0c", "3.0b", "2.4a"}) {
    CAPTURE(rom);
    TestMachine machine("applix", "1616", {{"rom", std::string(rom)}});
    machine.run(600);
    CHECK(machine.lit_pixels() > 1000);
  }
}

TEST_CASE("Applix: the ROM finds every size of memory (local)", "[applix]") {
  for (const char* expansion : {"0", "1", "2", "4"}) {
    CAPTURE(expansion);
    TestMachine machine("applix", "1616", {{"expansion", std::string(expansion)}});
    machine.run(600);
    CHECK(machine.lit_pixels() > 1000);
  }
}

TEST_CASE("Applix: a disk is read (local)", "[applix]") {
  TestMachine machine("applix", "1616");
  machine.insert_file("disk1", kDisk);
  machine.run(1500);
  auto* drives = machine.session().core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  CHECK(drives->drives().front().steps > 0);
}

// The disk's start-up file makes a file on it.
TEST_CASE("Applix: a disk is written (local)", "[applix]") {
  TestMachine machine("applix", "1616");
  machine.insert_file("disk1", kDisk);
  auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK_FALSE(bay->written(machine.slot("disk1"), 0).has_value());
  machine.run(2400);
  CHECK(bay->written(machine.slot("disk1"), 0).has_value());
}

TEST_CASE("Applix: states replay (local)", "[applix]") {
  TestMachine machine("applix", "1616");
  machine.insert_file("disk1", kDisk);
  machine.run(300);
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

TEST_CASE("Applix: every control exists once (local)", "[applix]") {
  TestMachine machine("applix", "1616");
  cores::testing::check_controls(machine);
}

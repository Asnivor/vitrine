// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// TeleNova's Compis: every ROM shows its picture, iRMX and MS-DOS start from their disks and answer the keyboard, and
// states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "compis";
const std::filesystem::path kSystem = kSoftware / "system2/compissys2.img";
const std::filesystem::path kDos = kSoftware / "msdos32/compismsdos.img";

} // namespace

TEST_CASE("Compis ROMs start (local)", "[compis][local]") {
  for (const char* rom : {"2.0", "3.02", "3.03"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("compis", "compis", {{"rom", std::string(rom)}});
      machine.run(600);
      CHECK(machine.lit_pixels() > 200); // ROM 2.0 writes only its name
    }
  }
}

TEST_CASE("Compis II starts with each board and memory (local)", "[compis][local]") {
  for (const char* graphics : {"hrg", "uhrg"}) {
    for (const char* memory : {"256", "512", "768"}) {
      DYNAMIC_SECTION(graphics << " " << memory) {
        TestMachine machine("compis", "compis2",
                            {{"graphics", std::string(graphics)}, {"memory", std::string(memory)}});
        machine.run(600);
        CHECK(machine.lit_pixels() > 300);
      }
    }
  }
}

TEST_CASE("Compis starts its system disk (local)", "[compis][local]") {
  TestMachine machine("compis", "compis");
  machine.insert_file("drive_a", kSystem);
  machine.run(2500);
  CHECK(machine.session().core().service<emu::DriveActivity>()->drives().front().steps > 5);
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("Compis II starts MS-DOS and answers its keyboard (local)", "[compis][local]") {
  TestMachine machine("compis", "compis2");
  machine.insert_file("drive_a", kDos);
  machine.run(3000);
  const auto before = machine.picture();
  machine.type("DIR\n", 6, 6);
  machine.run(300);
  CHECK(machine.rows_changed(before) > 30); // more than a cursor
}

TEST_CASE("Compis states replay (local)", "[compis][local]") {
  TestMachine machine("compis", "compis2", {{"coprocessor", true}, {"graphics", std::string("uhrg")}});
  machine.insert_file("drive_a", kDos);
  machine.run(400);
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 20 < 6 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

TEST_CASE("Compis controls are bound (local)", "[compis][local]") {
  TestMachine machine("compis", "compis");
  cores::testing::check_controls(machine);
}

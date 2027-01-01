// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Zenith Z-100: the monitor starts on the 8085, goes over to the 8088 and answers the keyboard, Z-DOS, MS-DOS and
// CP/M start from disks, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "z100/unpacked";
const std::filesystem::path kZdos = kSoftware / "zdos/system/ZDOSAPR83.imd/ZDOS1.IMD";
const std::filesystem::path kMsDos = kSoftware / "z100-msdos/system/msdos31-z100_imd/MSDOS31.IMD";
const std::filesystem::path kCpm85 = kSoftware / "cpm/system/HZ-CPM85-JUN83_IMD/ZCPM22-1.IMD";

int steps(TestMachine& machine) {
  return static_cast<int>(machine.session().core().service<emu::DriveActivity>()->drives().front().steps);
}

} // namespace

TEST_CASE("Z-100: the monitor starts and its keys are bound", "[z100][local]") {
  TestMachine machine("z100", "z100", {{"start", std::string("monitor")}});
  machine.run(900);
  CHECK(machine.lit_pixels() > 50); // its prompt, a pointing hand
  cores::testing::check_controls(machine);
}

TEST_CASE("Z-100: the monitor answers the keyboard", "[z100][local]") {
  TestMachine machine("z100", "z100", {{"start", std::string("monitor")}});
  machine.run(900);
  const int before = machine.lit_pixels();
  machine.type("H", 6, 60);
  CHECK(machine.lit_pixels() > before + 300); // the list of its commands
}

TEST_CASE("Z-100: its systems start from their disks", "[z100][local]") {
  for (const auto& disk : {kZdos, kMsDos, kCpm85}) {
    DYNAMIC_SECTION(disk.filename().string()) {
      TestMachine machine("z100", "z100");
      machine.insert_file("drive_a", disk);
      machine.run(2400);
      CHECK(steps(machine) > 5);
      CHECK(machine.lit_pixels() > 300);
    }
  }
}

TEST_CASE("Z-100: states replay", "[z100][local]") {
  TestMachine machine("z100", "z100");
  machine.insert_file("drive_a", kZdos);
  machine.run(600);
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 20 < 6 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

TEST_CASE("Z-100: CP/M-85 lists on the serial printer", "[z100][local][printer]") {
  TestMachine machine("z100", "z100");
  machine.insert_file("drive_a", kCpm85);
  machine.run(1800);
  const auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  machine.press({"Key Control", "Key P"});
  std::string printed;
  for (const char* key : {"Key D", "Key I", "Key R", "Key Enter"}) {
    for (int frame = 0; frame < 30; ++frame) {
      if (frame < 4) {
        machine.press({key}, 1, 0);
      } else {
        machine.run(1);
      }
      printed.append(printer->printed().begin(), printer->printed().end());
    }
  }
  for (int frame = 0; frame < 400; ++frame) {
    machine.run(1);
    printed.append(printer->printed().begin(), printer->printed().end());
  }
  CHECK(printed.starts_with("dir"));
  CHECK(printed.find("ASSIGN") != std::string::npos);
}

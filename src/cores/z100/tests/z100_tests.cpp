// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Zenith Z-100: the monitor starts on the 8085, goes over to the 8088 and answers the keyboard, Z-DOS, MS-DOS and
// CP/M start from disks, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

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

TEST_CASE("Z-100: PIP takes a file from a computer on the modem's port (local)", "[z100][serial][local]") {
  TestMachine machine("z100", "z100");
  machine.insert_file("drive_a", kCpm85);
  machine.run(1800);
  std::string text;
  for (int line = 1; line <= 20; ++line) {
    text += "LINE " + std::to_string(line) + " CAME BY CABLE\n";
  }
  machine.insert("serial", std::vector<std::uint8_t>(text.begin(), text.end()), "cable.txt");
  const std::string printed = machine.type_script("z100", "PIP LST:=UR1:\n~1500");
  INFO(printed);
  CHECK(printed.find("LINE 1 CAME BY CABLE") != std::string::npos);
  CHECK(printed.find("LINE 20 CAME BY CABLE") != std::string::npos);
}

TEST_CASE("Z-100: the debugger follows the 8085 and the 8088", "[z100][local][debugger]") {
  TestMachine machine("z100", "z100");
  machine.insert_file("drive_a", kCpm85);
  auto* debug = machine.session().core().service<emu::Debuggable>();
  auto* disassembler = machine.session().core().service<emu::Disassembler>();
  REQUIRE(debug != nullptr);
  REQUIRE(disassembler != nullptr);
  const auto has = [&](std::string_view name) {
    return std::ranges::any_of(debug->registers(), [&](const auto& shown) { return shown.name == name; });
  };
  bool first = false;  // the 8088's turn
  bool second = false; // the 8085's, which CP/M-85 runs on
  for (int frame = 0; frame < 1800 && !(first && second); ++frame) {
    machine.run(1);
    const bool is_8088 = disassembler->cpu_name() == "8088";
    (is_8088 ? first : second) = true;
    CHECK(has("CS") == is_8088);
    CHECK(has("HL") != is_8088);
  }
  CHECK(first);
  CHECK(second);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TRS-80 Model II and Model 12. Their ROMs and disks are local files; without them every test here is skipped.

#include "cores/shared/tests/test_machine.h"

#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDisks = cores::testing::kLocalData / "trs80m2";

// The video RAM as text, the reversed characters as the plain ones.
std::string screen(TestMachine& machine) {
  std::string out;
  for (int address = 0; address < 80 * 24; ++address) {
    const int code = machine.peek(static_cast<std::uint16_t>(address), "Video RAM") & 0x7F;
    out += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
  }
  return out;
}
bool wait_for(TestMachine& machine, std::string_view text, int frames) {
  return machine.run_until([&] { return screen(machine).find(text) != std::string::npos; }, frames);
}

} // namespace

TEST_CASE("TRS-80 Model II: with no disk every boot ROM asks for one (local)", "[trs80m2][local]") {
  const std::string rom = GENERATE("5", "3b", "3", "2", "1");
  TestMachine machine("trs80m2", "model2", {{"rom", rom}});
  const bool asked = wait_for(machine, "INSERT DISK", 1200);
  INFO("ROM " << rom << ": " << screen(machine));
  CHECK(asked);
}

TEST_CASE("TRS-80 Model II: every key has a control (local)", "[trs80m2][local]") {
  TestMachine machine("trs80m2", "model2");
  cores::testing::check_controls(machine);
}

TEST_CASE("TRS-80 Model II and 12: TRSDOS 2.0 starts, takes the date and lists its disk (local)", "[trs80m2][local]") {
  const std::string model = GENERATE("model2", "model12");
  TestMachine machine("trs80m2", model);
  machine.insert_file("disk1", kDisks / "tdos20a.imd");
  const bool asked = wait_for(machine, "Enter Date", 3000);
  INFO(model << ": " << screen(machine));
  REQUIRE(asked);
  machine.run(30);
  machine.type("12/31/1980\n");
  REQUIRE(wait_for(machine, "Enter Time", 600));
  machine.run(30);
  machine.type("\n");
  REQUIRE(wait_for(machine, "TRSDOS READY", 1200));
  machine.run(30);
  machine.type("DIR\n");
  CHECK(wait_for(machine, "BASIC", 1200));
}

TEST_CASE("TRS-80 Model II: CP/M 2.2 starts and lists its disk (local)", "[trs80m2][local]") {
  TestMachine machine("trs80m2", "model2");
  machine.insert_file("disk1", kDisks / "cpm22.imd");
  const bool started = wait_for(machine, "A>", 3000);
  INFO(screen(machine));
  REQUIRE(started);
  machine.run(30);
  machine.type("DIR\n");
  CHECK(wait_for(machine, "COM", 1200));
}

TEST_CASE("TRS-80 Model II: LS-DOS starts from a DMK image (local)", "[trs80m2][local]") {
  TestMachine machine("trs80m2", "model2");
  machine.insert_file("disk1", kDisks / "l2-631a.dmk");
  const bool started = wait_for(machine, "Date", 3000);
  INFO(screen(machine));
  CHECK(started);
}

TEST_CASE("TRS-80 Model II: a savestate halfway into TRSDOS replays the run (local)", "[trs80m2][local]") {
  TestMachine machine("trs80m2", "model2");
  machine.insert_file("disk1", kDisks / "tdos20a.imd");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{"Key 1"} : std::vector<std::string>{};
  });
}

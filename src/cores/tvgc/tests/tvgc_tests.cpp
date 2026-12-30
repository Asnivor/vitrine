// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kPrograms = cores::testing::kLocalData / "vc4000/elektor";

// Keys one after another: hexadecimal digits, and + as the monitor has it.
void type(TestMachine& machine, const std::string& keys) {
  for (const char key : keys) {
    machine.press({key == '+' ? std::string("Key Plus") : "Key " + std::string(1, key)}, 4, 6);
  }
}

void start_monitor(TestMachine& machine) {
  machine.run(60);
  machine.press({"Key Start"}, 5, 30);
}

} // namespace

TEST_CASE("TV Games Computer: bytes keyed in are in memory, and run (real monitor)", "[tvgc]") {
  for (const char* model : {"basic", "extended"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("tvgc", model);
      start_monitor(machine);
      machine.press({"Key MEM"}, 4, 6);
      CHECK(machine.lit_pixels() > 50);
      type(machine, "0900+");
      type(machine, "045ACC0A001B7E"); // LODI,R0 5A; STRA,R0 0A00; BCTR,UN itself
      CHECK(machine.peek(0x0900) == 0x04);
      CHECK(machine.peek(0x0906) == 0x7E);
      machine.press({"Key PC"}, 4, 6);
      type(machine, "0900+");
      machine.run(5);
      CHECK(machine.peek(0x0A00) == 0x5A);
    }
  }
}

TEST_CASE("TV Games Computer: a program file starts with PC and + (local)", "[tvgc]") {
  for (const char* name : {"07-1-Mastermind.tvc", "09-B-Awari.tvc", "10-1-Invaders.tvc", "10-2-Pinball.tvc",
                           "11-5-Asteroids.tvc", "11-F-CosmicAdventure.tvc"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("tvgc", "extended");
      machine.insert_file("program", kPrograms / name);
      start_monitor(machine);
      machine.press({"Key PC"}, 4, 15);
      CHECK((machine.peek(0x08BE) != 0 || machine.peek(0x08BF) != 0));
      const auto monitor = machine.picture();
      machine.press({"Key Plus"}, 4, 100);
      CHECK(machine.rows_changed(monitor) > 20);
    }
  }
}

TEST_CASE("TV Games Computer: what WCAS writes, RCAS reads (real monitor)", "[tvgc]") {
  TestMachine machine("tvgc", "extended");
  start_monitor(machine);
  machine.press({"Key MEM"}, 4, 6);
  type(machine, "0900+1122334455667788");
  machine.press({"Key WCAS"}, 4, 6);
  type(machine, "0900+0907+0900+1");
  machine.press({"Record Tape"}, 3, 10);
  machine.press({"Key Plus"}, 4, 0);
  machine.run(1'500);
  machine.press({"Stop Tape"}, 3, 5);
  machine.press({"Rewind Tape"}, 3, 5);

  machine.press({"Key MEM"}, 4, 6);
  type(machine, "0900+0000000000000000");
  REQUIRE(machine.peek(0x0903) == 0x00);
  machine.press({"Key RCAS"}, 4, 6);
  type(machine, "1+");
  machine.press({"Play Tape"}, 3, 0);
  machine.run(1'500);
  CHECK(machine.peek(0x0900) == 0x11);
  CHECK(machine.peek(0x0903) == 0x44);
  CHECK(machine.peek(0x0907) == 0x88);
}

TEST_CASE("TV Games Computer: a program replays after going back to a state (local)", "[tvgc][determinism]") {
  TestMachine machine("tvgc", "extended");
  machine.insert_file("program", kPrograms / "10-2-Pinball.tvc");
  start_monitor(machine);
  machine.press({"Key PC"}, 4, 15);
  machine.press({"Key Plus"}, 4, 30);
  cores::testing::check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
    return frame % 40 < 20 ? std::vector<std::string>{"P1 Left", "Key WCAS"} : std::vector<std::string>{"Key E"};
  });
}

TEST_CASE("TV Games Computer: an explosion is heard with the small sound board only (real monitor)", "[tvgc]") {
  // How many of the sound's steps from sample to sample are large, while a program that sets the register runs
  const auto rustle = [](bool fitted) {
    TestMachine machine("tvgc", "extended", {{"effects", fitted}});
    start_monitor(machine);
    machine.press({"Key MEM"}, 4, 6);
    type(machine, "0900+0410CC1E801B7E"); // LODI,R0 10; STRA,R0 1E80; BCTR,UN itself
    machine.press({"Key PC"}, 4, 6);
    type(machine, "0900+");
    int count = 0;
    for (int frame = 0; frame < 20; ++frame) {
      machine.run(1);
      const auto samples = machine.session().core().audio().samples;
      for (std::size_t at = 2; at < samples.size(); at += 2) {
        count += std::abs(samples[at] - samples[at - 2]) > 200 ? 1 : 0;
      }
    }
    return count;
  };
  const int without = rustle(false); // outside the CHECKs: it skips without firmware
  const int with = rustle(true);
  CHECK(without == 0);
  CHECK(with > 1'000);
}

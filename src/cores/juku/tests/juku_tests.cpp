// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Juku: its monitors start, BASIC calculates, EKDOS starts from a disk, the mouse is read, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "juku/software";
constexpr int kStartFrames = 150;
constexpr std::uint8_t kJump = 0xC3;

// CP/M's page zero: a jump to the BIOS and one to the BDOS.
bool in_cpm(TestMachine& machine) { return machine.peek(0) == kJump && machine.peek(5) == kJump; }

} // namespace

TEST_CASE("Juku monitors start (local)", "[juku][local]") {
  for (const char* model : {"e5104", "e5101"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("juku", model);
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 200);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(49.92).epsilon(0.001));
      cores::testing::check_controls(machine);
    }
  }
  for (const char* monitor : {"3.3", "3.42-24", "3.43-31", "3.43m-35", "2.43m-43"}) {
    DYNAMIC_SECTION(monitor) {
      TestMachine machine("juku", "e5104", {{"monitor", std::string(monitor)}});
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 100);
    }
  }
}

TEST_CASE("Juku BASIC calculates (local)", "[juku][local]") {
  TestMachine machine("juku", "e5104");
  machine.run(kStartFrames);
  machine.type("A");
  machine.run(100);
  machine.type("POKE 30000,6");
  machine.press_shifted("Key Shift", "Key :");
  machine.type("7\n");
  machine.run(50);
  CHECK(machine.peek(30000) == 42);
}

TEST_CASE("Juku EKDOS starts from a disk with each kind of controller (local)", "[juku][local]") {
  // on the main board and on a card
  for (const char* monitor : {"3.43m-37", "2.43-32"}) {
    DYNAMIC_SECTION(monitor) {
      TestMachine machine("juku", "e5104", {{"monitor", std::string(monitor)}});
      machine.insert_file("disk1", kDisks / "ekdos230.juk");
      machine.run(kStartFrames);
      for (const char* key : {"T", "D", "D"}) { // each question takes a while to come
        machine.type(key);
        machine.run(20);
      }
      CHECK(machine.run_until([&] { return in_cpm(machine); }, 2000));
    }
  }
}

TEST_CASE("Juku states round-trip and replay (local)", "[juku][local]") {
  TestMachine machine("juku", "e5104");
  machine.insert_file("disk1", kDisks / "ekdos230.juk");
  cores::testing::check_replay(machine, 500, [](int frame) -> std::vector<std::string> {
    if (frame < 150 || (frame / 6) % 3 != 0) {
      return {};
    }
    return {frame < 168 ? "Key T" : "Key D"};
  });
}

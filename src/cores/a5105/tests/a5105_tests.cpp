// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The A 5105: it starts in each of its shapes, BASIC calculates, tapes save and load, a disk starts, states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "a5105/zander";
constexpr int kStartFrames = 250;
constexpr std::uint16_t kProgram = 0x8001;

} // namespace

TEST_CASE("A 5105 starts with and without its disk unit (local)", "[a5105][local]") {
  for (const bool disk_unit : {true, false}) {
    DYNAMIC_SECTION("disk unit " << disk_unit) {
      TestMachine machine("a5105", "a5105", {{"disk_unit", disk_unit}});
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 500);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.08).epsilon(0.001));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("A 5105 BASIC calculates (local)", "[a5105][local]") {
  TestMachine machine("a5105", "a5105", {{"disk_unit", false}});
  machine.run(kStartFrames);
  machine.type("POKE 50000,6");
  machine.press_shifted("Key Shift", "Key +");
  machine.type("7\n");
  machine.run(50);
  CHECK(machine.peek(50000) == 42);
}

TEST_CASE("A 5105 loads a program at both speeds alike (local)", "[a5105][local]") {
  std::array<std::vector<std::uint8_t>, 2> loaded;
  for (const bool accelerate : {false, true}) {
    TestMachine machine("a5105", "a5105", {{"disk_unit", false}, {"accelerate", accelerate}});
    machine.insert_file("tape1", kSoftware / "games/HANOI.BAS");
    machine.run(kStartFrames);
    machine.type("CLOAD\n");
    machine.press({"Play Tape"});
    const auto file = cores::testing::read_file(kSoftware / "games/HANOI.BAS");
    machine.run_until([&] { return machine.peek(static_cast<std::uint16_t>(kProgram + 400)) == file[401]; }, 6000);
    machine.run(200);
    loaded[accelerate ? 1 : 0] = machine.memory(kProgram, 500);
    CHECK(loaded[accelerate ? 1 : 0] == std::vector<std::uint8_t>(file.begin() + 1, file.begin() + 501));
  }
  CHECK(loaded[0] == loaded[1]);
}

TEST_CASE("A 5105 states round-trip and replay (local)", "[a5105][local]") {
  TestMachine machine("a5105", "a5105");
  machine.insert_file("disk1", kSoftware / "BIC_DEMO.TD0");
  cores::testing::check_replay(machine, 500, [](int frame) -> std::vector<std::string> {
    if (frame < 250 || (frame / 6) % 3 != 0) {
      return {};
    }
    return {"Key A"};
  });
}

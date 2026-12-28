// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The K-2-8 with its own programs, which are local. Our test ROMs (tests/roms/k28) cover the wiring without.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

// The dark dots in the display's window.
int ink(TestMachine& machine) {
  constexpr std::size_t kWidth = 800;
  constexpr std::uint32_t kDark = 80;
  const auto picture = machine.picture();
  REQUIRE(picture.size() == kWidth * 612);
  int dark = 0;
  for (std::size_t y = 66; y < 150; ++y) {
    for (std::size_t x = 88; x < 712; ++x) {
      dark += (picture[y * kWidth + x] & 0xFF) < kDark ? 1 : 0;
    }
  }
  return dark;
}

} // namespace

TEST_CASE("K-2-8: it shows something, answers its keys, and goes off and on", "[k28]") {
  TestMachine machine("k28", "");
  REQUIRE(machine.run_until([&] { return ink(machine) > 300; }, 600));
  machine.run(120);
  const auto before = machine.picture();
  machine.press({"Select"}, 10, 120);
  machine.press({"Key A"}, 10, 240); // while it speaks it doesn't look at the keys
  CHECK(machine.rows_changed(before) > 10);
  machine.press({"Off"}, 10, 60);
  CHECK(ink(machine) == 0);
  machine.press({"On"}, 10, 10);
  CHECK(machine.run_until([&] { return ink(machine) > 300; }, 600));
}

TEST_CASE("K-2-8: a run comes out the same from a state in the middle", "[k28]") {
  TestMachine machine("k28", "");
  check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    switch (frame / 60) {
    case 4:
      return {"Select"};
    case 6:
      return {"Key C"};
    case 8:
      return {"Enter"};
    case 11:
      return {"Repeat"};
    default:
      return {};
    }
  });
}

TEST_CASE("K-2-8: a module has 16K at most", "[k28]") {
  TestMachine machine("k28", "");
  CHECK_THROWS(machine.insert("module", std::vector<std::uint8_t>(0x4001), "large.vsm"));
  CHECK_NOTHROW(machine.insert("module", std::vector<std::uint8_t>(0x4000), "blank.vsm"));
}

TEST_CASE("K-2-8: a module's words are spoken instead of its own (local)", "[k28]") {
  const auto folder = cores::testing::kLocalData / "consoles/k28/unpacked/k28";
  if (!std::filesystem::exists(folder / "spell1.bin")) {
    SKIP("tests/data/local/consoles/k28 isn't there");
  }
  // After two wrong tries it spells the word itself.
  const auto spelled = [&](const char* module) {
    TestMachine machine("k28", "");
    machine.insert_file("module", folder / module);
    machine.run(600);
    machine.press({"Enter"}, 10, 250);
    machine.press({"Module"}, 10, 60);
    machine.press({"Key A"}, 10, 60);
    machine.press({"Enter"}, 10, 500);
    machine.press({"Key Z"}, 10, 40);
    machine.press({"Enter"}, 10, 450);
    machine.press({"Key Z"}, 10, 40);
    machine.press({"Enter"}, 10, 400);
    return machine.picture();
  };
  CHECK((spelled("spell1.bin") != spelled("spell4.bin")));
}

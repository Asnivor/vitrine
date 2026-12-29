// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The K-2-8 of 1981 with its own programs, which are local. Our test ROMs (tests/roms/k28o) cover the wiring without.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_replay;
using cores::testing::TestMachine;

// The bright green dots in the display's window.
int glow(TestMachine& machine) {
  constexpr std::size_t kWidth = 980;
  constexpr std::uint32_t kBright = 150;
  const auto picture = machine.picture();
  REQUIRE(picture.size() == kWidth * 612);
  int bright = 0;
  for (std::size_t y = 54; y < 150; ++y) {
    for (std::size_t x = 102; x < 878; ++x) {
      bright += (picture[y * kWidth + x] >> 8 & 0xFF) > kBright ? 1 : 0;
    }
  }
  return bright;
}

} // namespace

TEST_CASE("K-2-8 of 1981: it shows something, answers its keys, and goes off and on", "[k28o]") {
  TestMachine machine("k28o", "");
  REQUIRE(machine.run_until([&] { return glow(machine) > 300; }, 900));
  machine.run(300);
  const auto before = machine.picture();
  machine.press({"Enter"}, 10, 240);
  machine.press({"Key A"}, 10, 240);
  CHECK(machine.rows_changed(before) > 10);
  machine.press({"Off"}, 20, 200);
  CHECK(glow(machine) == 0);
  machine.press({"On"}, 10, 10);
  CHECK(machine.run_until([&] { return glow(machine) > 300; }, 900));
}

TEST_CASE("K-2-8 of 1981: a run comes out the same from a state in the middle", "[k28o][determinism]") {
  TestMachine machine("k28o", "");
  check_replay(machine, 1200, [](int frame) -> std::vector<std::string> {
    switch (frame / 60) {
    case 6:
      return {"Enter"};
    case 11:
      return {"Key C"};
    case 14:
      return {"Repeat"};
    default:
      return {};
    }
  });
}

TEST_CASE("K-2-8 of 1981: a module has 16K at most", "[k28o]") {
  TestMachine machine("k28o", "");
  CHECK_THROWS(machine.insert("module", std::vector<std::uint8_t>(0x4001), "large.vsm"));
  CHECK_NOTHROW(machine.insert("module", std::vector<std::uint8_t>(0x4000), "blank.vsm"));
}

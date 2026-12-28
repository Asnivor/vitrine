// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The LK-3000 with its real modules, which are local. Our test ROMs (tests/roms/lk3000) cover the wiring without.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kModules = cores::testing::kLocalData / "consoles/lk3000/unpacked/lk3000";
const std::filesystem::path kOurs = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/lk3000";

} // namespace

TEST_CASE("LK-3000: without a module nothing shows, and a wrong one is refused", "[lk3000]") {
  TestMachine machine("lk3000", "");
  machine.run(10);
  const auto before = machine.picture();
  machine.run(60);
  CHECK(machine.rows_changed(before) == 0);
  CHECK_THROWS(machine.insert("module", std::vector<std::uint8_t>(0x7FF), "small.bin"));
  CHECK_THROWS(machine.insert("module", std::vector<std::uint8_t>(0x2801), "large.bin"));
}

TEST_CASE("LK-3000: a run comes out the same from a state in the middle", "[lk3000]") {
  TestMachine machine("lk3000", "");
  machine.insert_file("module", kOurs / "notebook.bin");
  check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
    return frame / 20 % 2 == 1 ? std::vector<std::string>{"Key Q"} : std::vector<std::string>{};
  });
}

TEST_CASE("LK-3000: its three modules answer their keys (local)", "[lk3000]") {
  if (!std::filesystem::exists(kModules / "german.bin")) {
    SKIP("tests/data/local/consoles/lk3000 isn't there");
  }
  for (const char* name : {"calc.bin", "german.bin", "notebook.bin"}) {
    INFO(name);
    TestMachine machine("lk3000", "");
    const auto off = machine.picture();
    machine.insert_file("module", kModules / name);
    machine.run(300);
    const auto before = machine.picture();
    CHECK(machine.rows_changed(off) > 10);
    machine.press({"Key B"}, 10, 60);
    machine.press({"Key E"}, 10, 60);
    CHECK(machine.rows_changed(before) > 0);
  }
}

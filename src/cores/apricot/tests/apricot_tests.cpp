// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const std::filesystem::path kDisks = kLocalData / "apricot/mame-sl";

} // namespace

TEST_CASE("Apricot: the ROM starts and asks for a disk", "[cores][apricot]") {
  TestMachine machine("apricot", "pc");
  machine.run(600);
  CHECK(machine.lit_pixels() > 2000);
  check_controls(machine);
}

TEST_CASE("Apricot: the older ROM starts", "[cores][apricot]") {
  TestMachine machine("apricot", "pc", {{"rom", std::string("ve007")}});
  machine.run(600);
  CHECK(machine.lit_pixels() > 2000);
}

TEST_CASE("Apricot: a disk starts, moved by the 8089", "[cores][apricot]") {
  TestMachine machine("apricot", "pc");
  machine.insert_file("drive_a", kDisks / "quest/quest.dsk");
  machine.run(400);
  const std::vector<std::uint8_t> before = machine.memory(0x4000, 0x400);
  machine.run(2000);
  CHECK(machine.memory(0x4000, 0x400) != before);
  CHECK(machine.lit_pixels() > 5000);
}

TEST_CASE("Apricot: a run goes on from a savestate as it went", "[cores][apricot][determinism]") {
  TestMachine machine("apricot", "pc");
  machine.insert_file("drive_a", kDisks / "quest/quest.dsk");
  check_replay(machine, 1200, [](int frame) -> std::vector<std::string> {
    return frame % 60 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

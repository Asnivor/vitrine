// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const std::filesystem::path kDisks = kLocalData / "apricot/mame-sl";

} // namespace

TEST_CASE("Apricot: the ROM starts and asks for a disk", "[apricot][local]") {
  TestMachine machine("apricot", "pc");
  machine.run(900);
  CHECK(machine.lit_pixels() > 1500);
  check_controls(machine);
}

TEST_CASE("Apricot: the older ROM starts", "[apricot][local]") {
  TestMachine machine("apricot", "pc", {{"rom", std::string("ve007")}});
  machine.run(900);
  CHECK(machine.lit_pixels() > 1500);
}

TEST_CASE("Apricot: a disk starts, moved by the 8089", "[apricot][local]") {
  TestMachine machine("apricot", "pc");
  machine.insert_file("drive_a", kDisks / "quest/quest.dsk");
  machine.run(400);
  const std::vector<std::uint8_t> before = machine.memory(0x4000, 0x400);
  machine.run(2000);
  CHECK(machine.memory(0x4000, 0x400) != before);
  CHECK(machine.lit_pixels() > 5000);
}

TEST_CASE("Apricot: a run goes on from a savestate as it went", "[apricot][local]") {
  TestMachine machine("apricot", "pc");
  machine.insert_file("drive_a", kDisks / "quest/quest.dsk");
  check_replay(machine, 1200, [](int frame) -> std::vector<std::string> {
    return frame % 60 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("Apricot Xi: it starts a floppy disk with an unformatted hard disk in", "[apricot][local]") {
  TestMachine machine("apricot", "xi");
  constexpr std::size_t kTenMegabytes = std::size_t{306} * 4 * 16 * 512;
  machine.insert("hard_disk", std::vector<std::uint8_t>(kTenMegabytes), "blank.img");
  machine.insert_file("drive_a", kDisks / "quest/quest.dsk");
  machine.run(3000);
  CHECK(machine.lit_pixels() > 5000);
}

TEST_CASE("Apricot Xi: it starts a floppy disk with no hard disk", "[apricot][local]") {
  TestMachine machine("apricot", "xi");
  machine.insert_file("drive_a", kDisks / "quest/quest.dsk");
  machine.run(3000);
  CHECK(machine.lit_pixels() > 5000);
}

TEST_CASE("Apricot F1: the ROM starts, and a workstation disk after it", "[apricot][local]") {
  TestMachine machine("apricot", "f1");
  machine.insert_file("drive_a", kDisks / "netf13/anwkfu02p.dsk");
  machine.run(300);
  CHECK(machine.lit_pixels() > 1000);
  check_controls(machine);
  // The ROM waits ten seconds for the keyboard to send the time.
  machine.press({"Key Time"});
  const std::string started = "Apricot Generic MS-DOS";
  CHECK(machine.run_until(
      [&] {
        const auto memory = machine.memory(0, 0x40000);
        return std::ranges::search(memory, started).begin() != memory.end();
      },
      2400));
}

TEST_CASE("Apricot F2: a run goes on from a savestate as it went", "[apricot][local]") {
  TestMachine machine("apricot", "f2");
  machine.insert_file("drive_b", kDisks / "netf13/anwkfu02p.dsk");
  check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    return frame % 60 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("Apricot Portable: the ROM finds nothing wrong, and a disk starts", "[apricot][local]") {
  TestMachine machine("apricot", "portable");
  machine.run(500);
  CHECK(machine.lit_pixels() > 1000);
  constexpr std::uint32_t kTestResult = 0x2800 + 0x30; // where the ROM's tests leave a number
  CHECK(machine.memory(kTestResult, 2) == std::vector<std::uint8_t>{0, 0});
  check_controls(machine);
  machine.insert_file("drive_a", kDisks / "netf13/anwkfu02p.dsk");
  const std::vector<std::uint8_t> before = machine.memory(0x8000, 0x400);
  machine.press({"Key Time"});
  machine.run(1500);
  CHECK(machine.memory(0x8000, 0x400) != before);
}

TEST_CASE("Apricot Portable: a run goes on from a savestate as it went", "[apricot][local]") {
  TestMachine machine("apricot", "portable");
  machine.insert_file("drive_a", kDisks / "netf13/anwkfu02p.dsk");
  check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    return frame % 60 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

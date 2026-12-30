// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The KIM-1: keying in, running, single steps, the display, tapes and programs from files.

#include "cores/boards/tests/board_tests.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::digits_shown;
using cores::testing::press_keys;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "boards/kim1_cass/kim1_cass";

// INC 0010, for ever
const std::vector<std::uint8_t> kCounter{0xE6, 0x10, 0x4C, 0x00, 0x02};

} // namespace

TEST_CASE("KIM-1 keys, display and running a program", "[kim1]") {
  TestMachine machine("kim1", "kim1");
  cores::testing::check_board(machine);
  machine.press({"Key RS"});
  press_keys(machine, "AD 0 2 0 0 DA E 6 + 1 0 + 4 C + 0 0 + 0 2");
  CHECK(machine.memory(0x200, 5) == kCounter);
  press_keys(machine, "AD 0 2 0 1");
  CHECK(digits_shown(machine) == "020110");
  press_keys(machine, "AD 0 2 0 0 GO");
  const auto before = machine.memory(0x10, 1);
  machine.run(3);
  CHECK(machine.memory(0x10, 1) != before);
  CHECK(digits_shown(machine) == "      "); // nothing lights them now
}

TEST_CASE("KIM-1 single steps through ST's vector", "[kim1]") {
  TestMachine machine("kim1", "kim1");
  machine.press({"Key RS"});
  press_keys(machine, "AD 1 7 F A DA 0 0 + 1 C"); // the NMI vector: the monitor's 1C00
  machine.insert("program", kCounter, "counter.bin");
  machine.run(3);
  machine.press({"Switch SST"});
  press_keys(machine, "AD 0 2 0 0 GO");
  CHECK(digits_shown(machine) == "02024C");
  press_keys(machine, "GO");
  CHECK(digits_shown(machine) == "0200E6");
}

TEST_CASE("KIM-1 programs from files start with GO", "[kim1]") {
  TestMachine machine("kim1", "kim1");
  machine.insert("program", kCounter, "counter.bin");
  machine.run(30);
  CHECK(digits_shown(machine) == "0200E6");
  press_keys(machine, "GO");
  CHECK(cores::testing::counting(machine, 0x10));
}

TEST_CASE("KIM-1 replays exactly", "[kim1]") {
  TestMachine machine("kim1", "kim1");
  cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key RS", "Key AD", "Key 0", "Key 2", "Key 0", "Key 0", "Key DA",
                                                "Key E",  "Key 6",  "Key +", "Key 1", "Key 0", "Key GO"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}

TEST_CASE("KIM-1 tapes save and load through the monitor", "[kim1]") {
  TestMachine machine("kim1", "kim1");
  machine.press({"Key RS"});
  std::vector<std::uint8_t> kim{'K', 'I', 'M', '1', 0x00, 0x02, 0x40, 0x00, 0x01};
  for (int index = 0; index < 0x40; ++index) {
    kim.push_back(static_cast<std::uint8_t>(index * 7));
  }
  machine.insert("tape", kim, "bytes.kim");
  press_keys(machine, "AD 0 0 F 1 DA 0 0 AD 1 7 F 9 DA 0 0 AD 1 8 7 3 GO");
  machine.press({"Play Tape"});
  CHECK(machine.run_until([&] { return digits_shown(machine).starts_with("0000"); }, 3000));
  CHECK(machine.peek(0x201) == 7);
  CHECK(machine.peek(0x23F) == static_cast<std::uint8_t>(0x3F * 7));
}

TEST_CASE("KIM-1 loads Microchess from its tape (local)", "[kim1][local]") {
  TestMachine machine("kim1", "kim1");
  machine.press({"Key RS"});
  machine.insert_file("tape", kSoftware / "mchess/microchess.wav");
  press_keys(machine, "AD 0 0 F 1 DA 0 0 AD 1 7 F 9 DA C 0 AD 1 8 7 3 GO");
  machine.press({"Play Tape"});
  CHECK(machine.run_until([&] { return digits_shown(machine).starts_with("0000"); }, 12000));
}

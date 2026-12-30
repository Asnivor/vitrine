// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The AIM 65 and the PC 100: the monitor's commands on the display and the printer, the languages, and programs from
// files.

#include "cores/boards/tests/board_tests.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::digits_shown;
using cores::testing::press_keys;
using cores::testing::TestMachine;

// The display's twenty characters.
std::string text_shown(TestMachine& machine) {
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("Display");
  REQUIRE(memory != nullptr);
  std::string text;
  for (std::uint64_t place = 0; place < memory->size(); ++place) {
    const std::uint8_t code = memory->peek(place);
    text += code >= 0x20 && code < 0x60 ? static_cast<char>(code) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, const std::string& words) {
  return text_shown(machine).find(words) != std::string::npos;
}
std::vector<std::uint8_t> bytes(const std::string& text) { return {text.begin(), text.end()}; }

// INC 0310, for ever
const std::vector<std::uint8_t> kCounter{0xEE, 0x10, 0x03, 0x4C, 0x00, 0x02};

} // namespace

TEST_CASE("AIM 65 starts, displays and runs", "[aim65]") {
  for (const std::string model : {"aim65", "pc100"}) {
    INFO(model);
    TestMachine machine("aim65", model);
    cores::testing::check_board(machine);
    machine.run(400);
    INFO(text_shown(machine));
    CHECK(shows(machine, "<"));
    machine.insert("program", kCounter, "counter.bin");
    machine.run(2);
    press_keys(machine, "G RETURN", 6, 10);
    machine.run(20);
    CHECK(cores::testing::counting(machine, 0x310));
  }
}

TEST_CASE("AIM 65 keys in memory with the monitor's M and /", "[aim65]") {
  TestMachine machine("aim65", "aim65");
  machine.run(400);
  press_keys(machine, "M 0 2 0 0 RETURN", 6, 10);
  machine.run(60);
  press_keys(machine, "/ E E 1 0 0 3", 6, 10);
  CHECK(machine.memory(0x200, 3) == std::vector<std::uint8_t>{0xEE, 0x10, 0x03});
}

TEST_CASE("AIM 65 prints what it displays", "[aim65]") {
  TestMachine machine("aim65", "aim65");
  std::size_t dots = 0;
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  for (int frame = 0; frame < 400; ++frame) {
    machine.run(1);
    dots += printer->printed_dots().size();
  }
  CHECK(dots >= 7u * 15u); // a line of characters at least
}

TEST_CASE("AIM 65 BASIC works out a sum (local)", "[aim65][local]") {
  TestMachine machine("aim65", "aim65", {{"rom", std::string("basic")}, {"ram", std::string("4")}});
  machine.run(400);
  press_keys(machine, "5", 6, 60);
  press_keys(machine, "RETURN", 6, 60);  // memory size
  press_keys(machine, "RETURN", 6, 120); // width
  press_keys(machine, "P R I N T 6", 6, 10);
  machine.press_shifted("Key LEFT SHIFT", "Key :", 6, 10); // *
  press_keys(machine, "7", 6, 10);
  machine.press({"Key RETURN"}, 6, 0);
  std::string seen;
  for (int frame = 0; frame < 240; ++frame) {
    machine.run(1);
    seen += text_shown(machine) + "|";
  }
  CHECK(seen.find(" 42") != std::string::npos);
}

TEST_CASE("AIM 65 programs as typed text", "[aim65]") {
  TestMachine machine("aim65", "aim65");
  machine.insert("program", bytes(";060200EE10034C00020157\n;0000010001\n"), "counter.ptp");
  machine.run(400);
  CHECK(machine.memory(0x200, 6) == kCounter);
}

TEST_CASE("AIM 65 replays exactly", "[aim65]") {
  TestMachine machine("aim65", "aim65");
  cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key SPACE", "Key M",      "Key 0", "Key 2", "Key 0",
                                                "Key 0",     "Key RETURN", "Key /", "Key A", "Key 9"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}

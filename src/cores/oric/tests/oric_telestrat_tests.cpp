// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Telestrat with its own ROMs and Stratsed (local only; without them these skip): the start from a disk, the
// cartridges' menu, Hyper-Basic, a program saved and loaded, and the reset button. (The joystick
// ports are in the test ROM, tests/roms/oric.)

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const TestMachine::Sync kTelestrat{{"machine", std::string("Telestrat")}};

std::string screen(TestMachine& m) {
  std::string out;
  for (int at = 0; at < 28 * 40; ++at) {
    const int c = m.peek(static_cast<std::uint16_t>(0xBB80 + at), "RAM") & 0x7F;
    out.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : ' ');
    if (at % 40 == 39) {
      out.push_back('\n');
    }
  }
  return out;
}

bool shows(TestMachine& m, std::string_view text, int frames) {
  return m.run_until([&] { return screen(m).find(text) != std::string::npos; }, frames);
}

void type(TestMachine& m, std::string_view text) {
  for (const char c : text) {
    switch (c) {
    case ' ':
      m.press({"Key SPACE"});
      break;
    case '\n':
      m.press({"Key RETURN"}, 4, 20);
      break;
    case '"':
      m.press_shifted("Key Left SHIFT", "Key Quote");
      break;
    case '*':
      m.press_shifted("Key Left SHIFT", "Key 8");
      break;
    case '(':
      m.press_shifted("Key Left SHIFT", "Key 9");
      break;
    case ')':
      m.press_shifted("Key Left SHIFT", "Key 0");
      break;
    case '#':
      m.press_shifted("Key Left SHIFT", "Key 3");
      break;
    default:
      m.press({std::string("Key ") + c});
    }
  }
}

void start_basic(TestMachine& m) {
  m.insert_file("drive_0", cores::testing::kLocalData / "oric/telestrat/STRATSED v2.0E (1986)(Oric International).dsk");
  REQUIRE(shows(m, "Votre choix:", 900));
  m.run(20);
  type(m, "2");
  REQUIRE(shows(m, "1- HYPER-BASIC", 200));
  m.run(20);
  type(m, "1");
  REQUIRE(shows(m, "44 Ko libres", 300));
  m.run(20);
}

} // namespace

TEST_CASE("Telestrat: Telemon finds the RAM, the drives and an empty drive A", "[oric][telestrat]") {
  TestMachine m("oric", "", kTelestrat);
  REQUIRE(shows(m, "Inserez une disquette", 400));
  CHECK(screen(m).find("64 Ko RAM, 56 Ko ROM") != std::string::npos);
  CHECK(screen(m).find("Drive:A-B") != std::string::npos);
  cores::testing::check_controls(m);
}

TEST_CASE("Telestrat: Stratsed starts, tells the cartridges from the empty banks, and Hyper-Basic runs",
          "[oric][telestrat]") {
  TestMachine m("oric", "", kTelestrat);
  start_basic(m);
  const auto text = screen(m);
  INFO(text);
  CHECK(text.find("STRATSED V2.0E") != std::string::npos);
  CHECK(text.find("TELEASS V1.0a") != std::string::npos);
  CHECK(text.find("TELEMATIC V2.0b") != std::string::npos);
  type(m, "PRINT 6*7\n");
  CHECK(shows(m, " 42", 100));
}

TEST_CASE("Telestrat: a program saved to the disk loads again", "[oric][telestrat]") {
  TestMachine m("oric", "", kTelestrat);
  start_basic(m);
  type(m, "10 PRINT 111*3\nSAVE \"V\"\n");
  m.run(600);
  type(m, "NEW\nLOAD \"V\"\n");
  m.run(300);
  type(m, "RUN\n");
  INFO(screen(m));
  CHECK(shows(m, " 333", 200));
}

TEST_CASE("Telestrat: the reset button starts Telemon again", "[oric][telestrat]") {
  TestMachine m("oric", "", kTelestrat);
  start_basic(m);
  type(m, "PRINT 6*7\n");
  REQUIRE(shows(m, " 42", 100));
  m.press({"Reset Button"});
  m.run(300);
  INFO(screen(m));
  CHECK(screen(m).find("PRINT 6*7") == std::string::npos);
}

TEST_CASE("Telestrat: replays the same from a state", "[oric][telestrat]") {
  TestMachine m("oric", "", kTelestrat);
  m.insert_file("drive_0", cores::testing::kLocalData / "oric/telestrat/STRATSED v2.0E (1986)(Oric International).dsk");
  cores::testing::check_replay(m, 700, [](int frame) -> std::vector<std::string> {
    return frame > 500 && frame % 20 < 4 ? std::vector<std::string>{"Key 2", "P1 Up"} : std::vector<std::string>{};
  });
}

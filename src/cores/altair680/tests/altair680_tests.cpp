// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Altair 680b: the monitor changes memory, Altair 680 BASIC from its tape calculates, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const std::filesystem::path kTapes = kLocalData / "m6800/altair680";

std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kDisplaySize = 2048;
  constexpr std::uint8_t kLowBits = 0x7F;
  std::string text;
  for (std::uint16_t address = 0; address < kDisplaySize; ++address) {
    const auto character = static_cast<char>(machine.peek(address, "Terminal RAM") & kLowBits);
    text += character >= ' ' ? character : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "altair680");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

// Types and waits until the screen shows the words.
bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  type(machine, script, static_cast<int>(script.size()) * 12 + 20);
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

std::vector<std::string> keys(int frame) {
  return frame % 10 < 4 ? std::vector<std::string>{"Key X"} : std::vector<std::string>{};
}

} // namespace

TEST_CASE("Altair 680b: the monitor shows memory and changes it", "[altair680][local]") {
  TestMachine machine("altair680", "");
  REQUIRE(machine.run_until([&] { return shows(machine, "."); }, 200));
  type(machine, "M0100~60{Key 5}A", 200);
  INFO(screen(machine));
  CHECK(machine.peek(0x0100, "RAM") == 0x5A);
  check_controls(machine);
  check_replay(machine, 60, keys);
}

TEST_CASE("Altair 680b: BASIC from its tape answers its questions and calculates", "[altair680][local]") {
  TestMachine machine("altair680", "");
  machine.insert_file("program", kTapes / "paper_basic.s19");
  REQUIRE(machine.run_until([&] { return shows(machine, "."); }, 200));
  REQUIRE(answers(machine, "J0000", "MEMORY SIZE?", 300));
  REQUIRE(answers(machine, "\n", "TERMINAL WIDTH?", 300));
  REQUIRE(answers(machine, "\n", "WANT SIN-COS-TAN-ATN?", 300));
  REQUIRE(answers(machine, "Y\n", "OK", 600));
  type(machine, "PRINT 1300+37\n", 400);
  INFO(screen(machine));
  CHECK(shows(machine, " 1337"));
  CHECK(shows(machine, "BYTES FREE"));
}

TEST_CASE("Altair 680b: a tape that isn't one is refused", "[altair680][local]") {
  TestMachine machine("altair680", "");
  CHECK_THROWS(machine.insert("program", std::vector<std::uint8_t>(100, 'x'), "bad.s19"));
}

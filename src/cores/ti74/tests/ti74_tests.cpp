// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TI-74 and TI-95 with TI's ROMs: what each says at its start, and its arithmetic, read from the display.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::TestMachine;

// The display's characters: the first line's sixteen, then the second's.
std::string shown(TestMachine& machine) {
  machine.run(2); // a picture is drawn, and the characters read from it
  std::string text;
  for (std::uint16_t at = 0; at < 31; ++at) {
    text += static_cast<char>(machine.peek(at, "Display"));
  }
  return text;
}

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "ti74");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

} // namespace

TEST_CASE("TI-74: BASIC after the start's warning", "[ti74][local]") {
  TestMachine machine("ti74", "ti74");
  check_controls(machine);
  machine.run(150);
  CHECK(shown(machine).find("Initialized") != std::string::npos);
  type(machine, "\n~60PRINT 6*7\n", 500);
  INFO(shown(machine));
  CHECK(shown(machine).find(" 42") != std::string::npos);
}

TEST_CASE("TI-95: the calculator", "[ti74][local]") {
  TestMachine machine("ti74", "ti95");
  check_controls(machine);
  machine.run(150);
  CHECK(shown(machine).find("MEMORY CLEARED") != std::string::npos);
  type(machine, "{Key CLEAR}~30 6*7=", 400);
  INFO(shown(machine));
  CHECK(shown(machine).find("42.") != std::string::npos);
}

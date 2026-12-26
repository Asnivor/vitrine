// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Cromemco's Single Card Computers with their own ROMs: Control BASIC on both, and the CB-308's monitor.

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

std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kDisplaySize = 2048;
  std::string text;
  for (std::uint16_t address = 0; address < kDisplaySize; ++address) {
    const auto character = static_cast<char>(machine.peek(address, "Terminal RAM") & 0x7F);
    text += character >= ' ' ? character : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "cromemco");
  typist.type(script);
  for (int frame = 0; frame < static_cast<int>(script.size()) * 12 + 20; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

} // namespace

TEST_CASE("Cromemco MCB-216: Control BASIC after two Returns", "[cromemco][local]") {
  TestMachine machine("cromemco", "mcb216");
  check_controls(machine);
  machine.run(60);
  REQUIRE(answers(machine, "\n~40\n", "OK", 300));
  CHECK(answers(machine, "PRINT 6*7\n", " 42", 300));
  INFO(screen(machine));
}

TEST_CASE("Cromemco CB-308: the monitor, and its BASIC from E400", "[cromemco][local]") {
  TestMachine machine("cromemco", "cb308");
  machine.run(60);
  REQUIRE(answers(machine, "\n~40\n", "CROMEMCO ZM1.4", 300));
  REQUIRE(answers(machine, "GE400\n", "OK", 300));
  CHECK(answers(machine, "PRINT 6*7\n", " 42", 300));
  INFO(screen(machine));
}

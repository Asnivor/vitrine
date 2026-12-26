// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Poly-88 with its own ROMs and tapes: the monitor's front panel, Tiny BASIC, a tape listed and loaded by the
// monitor, and PolyMorphic's BASIC from its tape.

#include "cores/registry.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

const std::filesystem::path kTapes = kLocalData / "s100b/poly88";

// The screen's letters; a byte without bit 7 is six blocks, shown as a space.
std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kSize = 1024;
  std::string text;
  for (std::uint16_t at = 0; at < kSize; ++at) {
    const std::uint8_t code = machine.peek(at, "Video RAM");
    text += (code & 0x80) != 0 && (code & 0x7F) >= ' ' && (code & 0x7F) < 0x7F ? static_cast<char>(code & 0x7F) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "poly88");
  typist.type(script);
  for (int frame = 0; frame < static_cast<int>(script.size()) * 12 + 20; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

} // namespace

TEST_CASE("Poly-88: the front panel", "[poly88][local]") {
  TestMachine machine("poly88", "");
  check_controls(machine);
  machine.run(30);
  // Ctrl-Z shows the registers and the memory at the program counter
  REQUIRE(answers(machine, "{Ctrl+Z}", "PC ", 120));
  CHECK(shows(machine, "SP "));
}

TEST_CASE("Poly-88: Tiny BASIC from Ctrl-C", "[poly88][local]") {
  TestMachine machine("poly88", "");
  machine.run(30);
  REQUIRE(answers(machine, "{Ctrl+C}", "TINY BASIC", 200));
  CHECK(answers(machine, "PRINT 6*7\n", " 42", 300));
  INFO(screen(machine));
}

TEST_CASE("Poly-88: a tape is listed without a name and loaded with it", "[poly88][local]") {
  TestMachine machine("poly88", "");
  machine.insert_file("tape", kTapes / "SMD.CAS");
  machine.run(30);
  // each record's name and number, in the 300 baud byte mode
  CHECK(answers(machine, "B\n", "SMD      0002", 1500));
  INFO(screen(machine));
}

TEST_CASE("Poly-88: BASIC from its tape, started as a game shelf would", "[poly88][local]") {
  TestMachine machine("poly88", "");
  const auto tape = cores::testing::read_file(kTapes / "BASIC.CAS");
  machine.insert("tape", tape, "BASIC.CAS");
  const auto* factory = cores::find_core("poly88");
  REQUIRE(factory != nullptr);
  const std::string script =
      host::loading_script(*factory, emu::SettingsValues(factory->sync_schema()), "BASIC.CAS", tape);
  CHECK(script == "~60PBASIC\n");
  REQUIRE(answers(machine, script, "Poly 88 BASIC version A00", 3200));
  CHECK(answers(machine, "PRINT 6*7\n", " 42", 300));
  INFO(screen(machine));
}

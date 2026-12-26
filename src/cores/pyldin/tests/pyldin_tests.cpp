// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Pyldin-601 with its own ROMs: UniDOS from the ROM disk and from floppies, UniBASIC, a file written to a floppy,
// and the 601A's 80 columns.

#include "cores/shared/tests/test_machine.h"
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

const std::filesystem::path kDisks = kLocalData / "m6800/pyldin";

// The text that the picture shows: 2000 characters cover both models' screens.
std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kText = 0xF000;
  constexpr std::uint16_t kSize = 2000;
  std::string text;
  for (std::uint16_t at = 0; at < kSize; ++at) {
    const auto character = static_cast<char>(machine.peek(static_cast<std::uint16_t>(kText + at), "RAM"));
    text += character >= ' ' && character < 0x7F ? character : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// Types and waits until the screen shows the words.
bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "pyldin");
  typist.type(script);
  for (int frame = 0; frame < static_cast<int>(script.size()) * 12 + 20; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

// UniDOS past its two questions, at the prompt of `drive`.
void start_dos(TestMachine& machine, std::string_view drive) {
  REQUIRE(machine.run_until([&] { return shows(machine, "Enter new date:"); }, 2500));
  REQUIRE(answers(machine, "\n", "Enter new time:", 300));
  REQUIRE(answers(machine, "\n", std::string(drive) + ":\\>", 300));
}

} // namespace

TEST_CASE("Pyldin-601: UniDOS from the ROM disk, and UniBASIC", "[pyldin][local]") {
  TestMachine machine("pyldin", "pyl601");
  check_controls(machine);
  start_dos(machine, "C");
  REQUIRE(answers(machine, "DIR\n", "BASIC    CMD", 600));
  REQUIRE(answers(machine, "BASIC\n", "bytes free memory", 1200));
  CHECK(answers(machine, "PRINT 6*7;\"!\"\n", "42!", 300));
  INFO(screen(machine));
}

TEST_CASE("Pyldin-601: UniDOS from a floppy", "[pyldin][local]") {
  TestMachine machine("pyldin", "pyl601");
  machine.insert_file("disk1", kDisks / "system.img");
  start_dos(machine, "A");
  CHECK(shows(machine, "Vers. 3.20"));
}

TEST_CASE("Pyldin-601: a floppy's files, and one written to it", "[pyldin][local]") {
  TestMachine machine("pyldin", "pyl601");
  machine.insert_file("disk1", kDisks / "games.img");
  start_dos(machine, "C");
  REQUIRE(answers(machine, "DIR A:\n", "XONIX    CMD", 900));
  machine.run(300); // the rest of the listing: what is typed meanwhile is lost
  // the disk's root directory has sixteen places and all are taken: into a directory of its own, then
  CHECK(answers(machine, "COPY GD.JOB A:\\BACK\n", "1 File(s) copied", 900));
  machine.run(200);
  CHECK(answers(machine, "DIR A:\\BACK\\GD.*\n", "GD       JOB", 900));
  INFO(screen(machine));
}

TEST_CASE("Pyldin-601A: 80 columns", "[pyldin][local]") {
  TestMachine machine("pyldin", "pyl601a");
  start_dos(machine, "C");
  // the prompt's line is 80 characters after the question's
  const std::string text = screen(machine);
  const auto question = text.find("Enter new time:");
  REQUIRE(question != std::string::npos);
  CHECK(text.substr(question + 80, 4) == "C:\\>");
}

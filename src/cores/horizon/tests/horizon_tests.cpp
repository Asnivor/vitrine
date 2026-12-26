// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Horizon with its controller's PROM and North Star's own disks: DOS and BASIC, a file made on the disk, a single
// density disk in the second drive, and CP/M.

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

const std::filesystem::path kDisks = kLocalData / "s100b/horizon";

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

// Types and waits until the screen shows the words.
bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "horizon");
  typist.type(script);
  for (int frame = 0; frame < static_cast<int>(script.size()) * 12 + 20; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

} // namespace

TEST_CASE("Horizon: North Star DOS starts from the PROM, and BASIC reckons", "[horizon][local]") {
  TestMachine machine("horizon", "");
  check_controls(machine);
  machine.insert_file("disk1", kDisks / "nsdos52q.nsi");
  REQUIRE(machine.run_until([&] { return shows(machine, "NORTH STAR DOS 5.2"); }, 800));
  REQUIRE(answers(machine, "GO BASIC\n", "READY", 900));
  CHECK(answers(machine, "PRINT 6*7\n", " 42 ", 300));
  INFO(screen(machine));
}

TEST_CASE("Horizon: a file made on the disk, and a single density disk in drive 2", "[horizon][local]") {
  TestMachine machine("horizon", "");
  machine.insert_file("disk1", kDisks / "nsdos52q.nsi");
  machine.insert_file("disk2", kDisks / "games1.nsi");
  REQUIRE(machine.run_until([&] { return shows(machine, "NORTH STAR DOS 5.2"); }, 800));
  machine.run(60);
  REQUIRE(answers(machine, "LI 2\n", "BATLSHIP", 900));
  machine.run(200); // the rest of the list: what is typed meanwhile is lost
  REQUIRE(answers(machine, "CR ZTEST 4\n", "+", 600));
  machine.run(200);
  REQUIRE(answers(machine, "LI\n", "PRESS RETURN", 900));
  CHECK(answers(machine, "\n", "ZTEST", 600));
  INFO(screen(machine));
  auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(bay->written(0, 0).has_value());
}

TEST_CASE("Horizon: a single density DOS on the single density controller", "[horizon][local]") {
  TestMachine machine("horizon", "", {{"controller", std::string("single")}});
  machine.insert_file("disk1", kDisks / "nsdos51s.nsi");
  REQUIRE(machine.run_until([&] { return shows(machine, "NORTH STAR DOS 5.1S"); }, 900));
  machine.run(60);
  CHECK(answers(machine, "LI\n", "FPBASIC", 900));
  INFO(screen(machine));
}

TEST_CASE("Horizon: CP/M 2.2", "[horizon][local]") {
  TestMachine machine("horizon", "");
  machine.insert_file("disk1", kDisks / "n2212_64.nsi");
  REQUIRE(machine.run_until([&] { return shows(machine, "A>"); }, 900));
  CHECK(shows(machine, "64K CP/M vers 2.2"));
  CHECK(answers(machine, "DIR\n", "COM", 900));
  INFO(screen(machine));
}

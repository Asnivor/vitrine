// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Research Machines' 380Z: each monitor starts, its disks start CP/M, BASIC runs, tapes come back, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kStartFrames = 150;
constexpr int kDiskFrames = 1200;

// The text on the screen; the scroll register moves the rows, so they come in the memory's order. COS 3.4 writes the
// letter O as code 0.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 80; ++column) {
      const std::uint8_t value = machine.peek(static_cast<std::uint16_t>(row * 80 + column), "Picture");
      text += value == 0 ? 'O' : value >= 0x20 && value < 0x7F ? static_cast<char>(value) : ' ';
    }
    while (!text.empty() && text.back() == ' ') {
      text.pop_back();
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  const std::string now = screen(machine);
  INFO(now);
  CAPTURE(text);
  const bool found = now.find(text) != std::string::npos;
  CHECK(found);
  return found;
}

void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!\"#$%&'()=~|`{+*}<>?";
  constexpr std::string_view kUnder = "123456789-^\\@[;:],./";
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"});
      machine.run(20);
    } else if (character == ' ') {
      machine.press({"Key Space"});
    } else if (const auto place = kShifted.find(character); place != std::string_view::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kUnder[place]);
    } else {
      machine.press({std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(character)))});
    }
  }
}

std::filesystem::path disk(std::string_view name) {
  return cores::testing::kLocalData / "z80eu/archive-org/rml380z-wiki/x/images" / name;
}

} // namespace

TEST_CASE("380Z: each monitor starts", "[rm380z]") {
  SECTION("COS 4.0") {
    TestMachine machine("rm380z", "cos40");
    machine.run(kStartFrames);
    shows(machine, "COS 4.0B/M");
    CHECK(machine.lit_pixels() > 200);
    CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(4e6 / (312 * 256)));
  }
  SECTION("COS 3.4") {
    TestMachine machine("rm380z", "cos34");
    machine.run(kStartFrames);
    shows(machine, "COS 3.4");
    CHECK(machine.lit_pixels() > 200);
    CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(4e6 / (312 * 256)));
  }
}

TEST_CASE("380Z: controls", "[rm380z]") {
  TestMachine cos40("rm380z", "cos40");
  cores::testing::check_controls(cos40);
  TestMachine cos34("rm380z", "cos34");
  cores::testing::check_controls(cos34);
}

TEST_CASE("380Z: CP/M and BASIC run from a disk", "[rm380z]") {
  for (const std::string model : {"cos40", "cos34"}) {
    TestMachine machine("rm380z", model);
    machine.insert_file("disk1", disk("380Z SYS.IMG"));
    machine.insert_file("disk2", disk("EXTBASHR.IMD"));
    machine.run(kStartFrames);
    type(machine, "b");
    machine.run(kDiskFrames);
    INFO(model);
    shows(machine, "A>");
    type(machine, "b:\n");
    machine.run(300); // it doesn't hear the keyboard while it reads the disk
    type(machine, "basics\n");
    machine.run(kDiskFrames);
    type(machine, "print 6*7\n");
    machine.run(60);
    shows(machine, " 42");
  }
}

TEST_CASE("380Z: a disk with 17 sectors a track starts", "[rm380z]") {
  TestMachine machine("rm380z", "cos40");
  machine.insert_file("disk1", disk("EXTBASHR.IMD"));
  machine.run(kStartFrames);
  type(machine, "b");
  machine.run(kDiskFrames);
  shows(machine, "A>");
}

TEST_CASE("380Z: COS 3.4 writes memory to a tape and loads it", "[rm380z]") {
  TestMachine machine("rm380z", "cos34");
  machine.run(kStartFrames);
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(memory != nullptr);
  constexpr int kFrom = 0x4000;
  constexpr int kBytes = 256;
  const auto expected = [](int place) { return static_cast<std::uint8_t>(place * 7 + 3); };
  for (int place = 0; place < kBytes; ++place) {
    memory->poke(static_cast<std::uint64_t>(kFrom + place), expected(place));
  }
  const auto blank = machine.session().core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  machine.insert("tape", blank->image, "blank.csw");
  type(machine, "d");
  type(machine, "test\n4000\n40ff\n4000\n0\n");
  machine.press({"Record Tape"});
  machine.run(2500);
  machine.press({"Stop Tape"});

  for (int place = 0; place < kBytes; ++place) {
    memory->poke(static_cast<std::uint64_t>(kFrom + place), 0);
  }
  machine.press({"Rewind Tape"});
  type(machine, "l");
  type(machine, "test\n");
  machine.press({"Play Tape"});
  machine.run(2500);
  int wrong = 0;
  for (int place = 0; place < kBytes; ++place) {
    wrong += memory->peek(static_cast<std::uint64_t>(kFrom + place)) != expected(place) ? 1 : 0;
  }
  CHECK(wrong == 0);
}

TEST_CASE("380Z: states replay", "[rm380z]") {
  TestMachine machine("rm380z", "cos40");
  machine.insert_file("disk1", disk("380Z SYS.IMG"));
  machine.run(kStartFrames);
  type(machine, "b");
  cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
    if (frame % 40 < 5) {
      return {"Key D"};
    }
    return {};
  });
}

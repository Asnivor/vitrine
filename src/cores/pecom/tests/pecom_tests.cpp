// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Pecom 32 and 64: BASIC, CAPS, program files, a real tape and their own, the tone and states.

#include "cores/shared/tests/vis_machine_test.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::VisMachine;

const std::filesystem::path kLocal = cores::testing::kLocalData / "cdp1802";
const std::filesystem::path kSoftware = kLocal / "emma02/data/Pecom";

const std::map<char, char> kShifted = {{'"', '2'}, {'(', '8'}, {')', '9'}, {'*', ':'},
                                       {'+', ';'}, {'-', '='}, {'<', ','}, {'>', '.'}};

// A key that is down while BASIC still works on the line before is taken for one with CTRL: both are on EF1, with the
// predisplay signal.
constexpr int kAfterLine = 20;

struct Pecom : VisMachine {
  explicit Pecom(const std::string& model = "pecom64", const Sync& sync = {})
      : VisMachine("pecom", model, kShifted, sync) {
    REQUIRE(wait_for("READY", 100));
    run(20);
  }
};

} // namespace

TEST_CASE("Pecom BASIC answers (local)", "[pecom][local]") {
  struct Case {
    const char* model;
    const char* rom;
    const char* title;
  };
  for (const Case& each :
       {Case{"pecom32", "4", "PECOM 32"}, Case{"pecom64", "1", "PECOM 64"}, Case{"pecom64", "4", "VER. 4.0"}}) {
    DYNAMIC_SECTION(each.model << " " << each.rom) {
      Pecom machine(each.model, {{"rom", std::string(each.rom)}});
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.09).epsilon(0.001));
      CHECK(machine.shows(each.title));
      machine.type_text("PRINT 6*7\n");
      machine.run(20);
      CHECK(machine.shows("42"));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Pecom CAPS gives small letters (local)", "[pecom][local]") {
  Pecom machine;
  machine.type_text("ABC");
  CHECK(machine.shows("ABC"));
  machine.press({"Key Caps"}, 4, 4);
  machine.type_text("DEF");
  CHECK(machine.shows("ABCdef"));
  machine.press({"Key Caps"}, 4, 4);
  machine.type_text("G");
  CHECK(machine.shows("ABCdefG"));
}

TEST_CASE("Pecom program files run (local)", "[pecom][local]") {
  for (const char* name : {"Lavirint.pecom", "Xbomber.pecom", "Bioritam.pecom"}) {
    DYNAMIC_SECTION(name) {
      Pecom machine;
      machine.insert_file("program", kSoftware / name);
      machine.run(60);
      machine.type_text("RUN\n");
      machine.run(250);
      CHECK_FALSE(machine.shows("ERR CODE"));
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("Pecom COLOR reaches every line of every character (local)", "[pecom][local]") {
  // It stores each line as the predisplay signal allows, and the last store before the display comes in the line of
  // warning. Lopov i Bankar writes in yellow on blue; a line missed stays black.
  Pecom machine;
  machine.insert_file("program", kSoftware / "Lopov i Bankar.pecom");
  machine.run(60);
  machine.type_text("RUN\n");
  REQUIRE(machine.wait_for("SU VAM POTREBNA UPUTSTVA", 1200));
  machine.run(60);
  CHECK(machine.colours().size() == 2);
}

TEST_CASE("Pecom tapes of the time load (local)", "[pecom][local]") {
  // Sam Svoj Kompozitor, Ei Racunari, 1985: against the same program as a file
  const auto expected = cores::testing::read_file(kSoftware / "Sam Svoj Kompozitor.pecom");
  if (expected.empty()) {
    SKIP("Local software is missing");
  }
  constexpr std::size_t kHeader = 15;
  const std::vector<std::uint8_t> program(expected.begin() + kHeader, expected.end());
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    Pecom machine("pecom64", {{"accelerate", accelerate}});
    machine.insert_file("tape", kLocal / "pecom-tapes/Sam Svoj Kompozitor.wav");
    machine.type_text("PLOAD\n");
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !machine.tape_playing(); }, 10'000));
    frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
    machine.run(20);
    CHECK(machine.memory(0x200, program.size()) == program);
  }
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("Pecom saves to tape and loads it again (local)", "[pecom][local]") {
  Pecom machine;
  machine.type_text("10 PRINT 1234*5\n");
  machine.run(kAfterLine);
  const auto program = machine.memory(0x200, 32);
  machine.press({"Record Tape"}, 1, 0);
  machine.type_text("PSAVE\n");
  machine.run(2800); // each of its two leaders takes eighteen seconds
  machine.press({"Stop Tape"}, 1, 1);
  machine.press({"Rewind Tape"}, 1, 1);
  machine.type_text("NEW\n");
  machine.run(kAfterLine);
  machine.type_text("PLOAD\n");
  machine.press({"Play Tape"}, 1, 0);
  REQUIRE(machine.run_until([&] { return !machine.tape_playing(); }, 4000));
  machine.run(20);
  CHECK(machine.memory(0x200, 32) == program);
  machine.type_text("RUN\n");
  machine.run(20);
  CHECK(machine.shows("6170"));
}

TEST_CASE("Pecom tone (local)", "[pecom][local]") {
  Pecom machine;
  machine.type_text("TONE(80,3,9)\n");
  machine.run(20);
  constexpr int kFrames = 50;
  CHECK(machine.crossings(kFrames) / 2.0 == Catch::Approx(2'813'000 / 512.0 * 8 / 81 * kFrames / 50.09).epsilon(0.02));
}

TEST_CASE("Pecom states round-trip and replay (local)", "[pecom][local]") {
  for (const char* model : {"pecom32", "pecom64"}) {
    DYNAMIC_SECTION(model) {
      Pecom machine(model);
      machine.insert_file("program", kSoftware / "Xbomber.pecom");
      machine.run(60);
      machine.type_text("RUN\n");
      cores::testing::check_replay(machine, 301, [](int frame) {
        return (frame / 10) % 3 == 0 ? std::vector<std::string>{"Key Space"} : std::vector<std::string>{};
      });
    }
  }
}

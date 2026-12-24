// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Telmac TMC-600: BASIC, colour, program files, tapes, the printer, the tone and states.

#include "cores/shared/tests/vis_machine_test.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::VisMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "cdp1802/emma02/data/TMC600";

const std::map<char, char> kShifted = {{'"', '2'}, {'(', '8'}, {')', '9'}, {'*', ':'}, {'+', ';'}, {'=', '-'}};

struct Tmc600 : VisMachine {
  explicit Tmc600(const Sync& sync = {}) : VisMachine("tmc600", "tmc600", kShifted, sync) {
    run(100);
    type_text("C"); // a cold start
    REQUIRE(wait_for("READY", 100));
    run(20);
  }
};

} // namespace

TEST_CASE("TMC-600 BASIC answers (local)", "[tmc600][local]") {
  Tmc600 machine;
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.09).epsilon(0.001));
  CHECK(machine.session().core().video().height == 294);
  machine.type_text("PRINT 6*7\n");
  machine.run(20);
  CHECK(machine.shows("42"));
  cores::testing::check_controls(machine);
}

TEST_CASE("TMC-600 program files run (local)", "[tmc600][local]") {
  for (const char* name : {"demo.tmc600", "snoopy.tmc600", "Xbomber_16k.tmc600", "Xchase_37k.tmc600"}) {
    DYNAMIC_SECTION(name) {
      Tmc600 machine;
      machine.insert_file("program", kSoftware / name);
      machine.run(60);
      machine.type_text("RUN\n");
      machine.run(250);
      CHECK_FALSE(machine.shows("ERR CODE"));
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("TMC-600 programs need their memory (local)", "[tmc600][local]") {
  Tmc600 machine({{"ram", std::string("8")}});
  CHECK_THROWS_AS(machine.insert_file("program", kSoftware / "Xchase_37k.tmc600"), std::runtime_error);
}

TEST_CASE("TMC-600 colours each character (local)", "[tmc600][local]") {
  Tmc600 machine;
  machine.insert_file("program", kSoftware / "demo.tmc600");
  machine.run(60);
  machine.type_text("RUN\n");
  std::set<std::uint32_t> colours;
  for (int step = 0; step < 40; ++step) {
    machine.run(10);
    const auto video = machine.session().core().video();
    const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
    colours.insert(video.pixels, video.pixels + count);
  }
  CHECK(colours.size() >= 4);
}

TEST_CASE("TMC-600 tapes save and load, accelerated or not (local)", "[tmc600][local]") {
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    Tmc600 machine({{"accelerate", accelerate}});
    machine.type_text("10 PRINT 1234*5\n");
    const auto program = machine.memory(0x6300, 32);
    machine.press({"Record Tape"}, 1, 0);
    machine.type_text("PSAVE\n");
    machine.run(1200);
    machine.press({"Stop Tape"}, 1, 1);
    machine.press({"Rewind Tape"}, 1, 1);
    machine.type_text("NEW\n");
    machine.run(10);
    machine.type_text("PLOAD\n");
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !machine.tape_playing(); }, 3000));
    frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
    machine.run(20);
    CHECK(machine.memory(0x6300, 32) == program);
    machine.type_text("RUN\n");
    machine.run(20);
    CHECK(machine.shows("6170"));
  }
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("TMC-600 tone (local)", "[tmc600][local]") {
  Tmc600 machine;
  machine.type_text("H=BEEP(80,4,16)\n");
  machine.run(20);
  constexpr int kFrames = 50;
  CHECK(machine.crossings(kFrames) / 2.0 == Catch::Approx(3'579'545 / 512.0 * 16 / 81 * kFrames / 50.09).epsilon(0.02));
}

TEST_CASE("TMC-600 states round-trip and replay (local)", "[tmc600][local]") {
  Tmc600 machine;
  machine.insert_file("program", kSoftware / "Xbomber_16k.tmc600");
  machine.run(60);
  machine.type_text("RUN\n");
  cores::testing::check_replay(machine, 301, [](int frame) {
    return (frame / 10) % 3 == 0 ? std::vector<std::string>{"Key Space"} : std::vector<std::string>{};
  });
}

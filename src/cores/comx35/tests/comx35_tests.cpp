// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The COMX-35: both BASICs, PAL and NTSC, program files, tapes, the expansion box's disks and joysticks, sound and
// states.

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

const std::filesystem::path kSoftware = cores::testing::kLocalData / "cdp1802/emma02/data/Comx";

const std::map<char, char> kShifted = {{'"', '2'}, {'(', '<'}, {')', '>'}, {'@', '0'}, {':', '.'}, {'$', '4'}};

struct Comx : VisMachine {
  explicit Comx(const std::string& model = "comx35p", const Sync& sync = {})
      : VisMachine("comx35", model, kShifted, sync) {}

  // Past the title, which waits for a key, to BASIC's prompt.
  void start() {
    run(230);
    press({"Key Enter"}, 8, 0);
    REQUIRE(wait_for("READY", 200));
    run(30);
  }
};

} // namespace

TEST_CASE("COMX-35 pictures and frame rates (local)", "[comx35][local]") {
  Comx pal;
  CHECK(pal.session().core().refresh_rate().to_double() == Catch::Approx(50.09).epsilon(0.001));
  CHECK(pal.session().core().video().width == 294);
  CHECK(pal.session().core().video().height == 294);
  Comx ntsc("comx35n");
  CHECK(ntsc.session().core().refresh_rate().to_double() == Catch::Approx(60.11).epsilon(0.001));
  CHECK(ntsc.session().core().video().height == 242);
}

TEST_CASE("COMX-35 BASIC answers (local)", "[comx35][local]") {
  for (const char* model : {"comx35p", "comx35n"}) {
    for (const char* version : {"1.00", "1.01"}) {
      DYNAMIC_SECTION(model << " BASIC " << version) {
        Comx machine(model, {{"basic", std::string(version)}});
        machine.run(230);
        // the title: COMX in four colours between two lines, which are green on PAL and yellow like the C on NTSC
        CHECK(machine.lit_pixels() == 624);
        CHECK(machine.colours().size() == (std::string_view(model) == "comx35p" ? 6 : 5));
        machine.press({"Key Enter"}, 8, 0);
        REQUIRE(machine.wait_for("READY", 200));
        CHECK(machine.shows(std::string("BASIC V") + version));
        machine.type_text("PRINT 6*7\n");
        machine.run(20);
        CHECK(machine.shows("42"));
        cores::testing::check_controls(machine);
      }
    }
  }
}

TEST_CASE("COMX-35 program files run (local)", "[comx35][local]") {
  for (const char* name : {"Games/Space Invaders.comx", "Games/Diver.comx", "Games/Xbomber.comx"}) {
    DYNAMIC_SECTION(name) {
      Comx machine;
      machine.insert_file("program", kSoftware / name);
      machine.start();
      machine.run(30);
      machine.type_text("RUN\n");
      machine.run(250);
      CHECK_FALSE(machine.shows("ERR CODE"));
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("COMX-35 music (local)", "[comx35][local]") {
  Comx machine;
  machine.start();
  machine.type_text("MUSIC(1,4,9)\n");
  machine.run(20);
  constexpr int kFrames = 50;
  CHECK(machine.crossings(kFrames) / 2.0 == Catch::Approx(511 * kFrames / 50.09).epsilon(0.02));
}

TEST_CASE("COMX-35 tapes save and load, accelerated or not (local)", "[comx35][local]") {
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    Comx machine("comx35p", {{"accelerate", accelerate}});
    machine.start();
    machine.type_text("10 PRINT 1234*5\n20 REM ABCDEFGHIJKLM\n");
    const auto program = machine.memory(0x4400, 64);
    machine.press({"Record Tape"}, 1, 0);
    machine.type_text("PSAVE\n");
    machine.run(2000);
    machine.press({"Stop Tape"}, 1, 1);
    machine.press({"Rewind Tape"}, 1, 1);
    machine.type_text("NEW\n");
    machine.run(10);
    machine.type_text("PLOAD\n");
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !machine.tape_playing(); }, 3000));
    const std::size_t index = accelerate ? 1 : 0;
    frames[index] = machine.session().core().counters().frame - start;
    machine.run(20);
    loaded[index] = machine.memory(0x4400, 64);
    CHECK(loaded[index] == program);
    machine.type_text("RUN\n");
    machine.run(20);
    CHECK(machine.shows("6170"));
  }
  CHECK(loaded[0] == loaded[1]);
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("COMX-35 disks list and load (local)", "[comx35][local]") {
  Comx machine("comx35p", {{"expansion", std::string("box")}});
  machine.insert_file("disk1", kSoftware / "Disks/games.img");
  machine.start();
  machine.type_text("DOS CAT\n");
  REQUIRE(machine.wait_for("SPACE INVADERS", 600));
  machine.run(300);
  machine.type_text("DOS RUN,\"SPACE INVADERS\"\n");
  machine.run(900);
  CHECK_FALSE(machine.shows("ERR CODE"));
  CHECK_FALSE(machine.shows("READY"));
  CHECK(machine.lit_pixels() > 200);
}

TEST_CASE("COMX-35 disks are written (local)", "[comx35][local]") {
  std::vector<std::uint8_t> image;
  {
    Comx machine("comx35p", {{"expansion", std::string("box")}});
    machine.insert_file("disk1", kSoftware / "Disks/games.img");
    machine.start();
    machine.type_text("10 PRINT 77*11\n");
    machine.type_text("DOS SAVE,\"MINE\"\n");
    machine.run(600);
    CHECK_FALSE(machine.shows("ERR CODE"));
    const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk1"), 0);
    REQUIRE(written.has_value());
    image = written->image;
  }
  Comx machine("comx35p", {{"expansion", std::string("box")}});
  machine.insert("disk1", image, "mine.img");
  machine.start();
  machine.type_text("DOS RUN,\"MINE\"\n");
  CHECK(machine.wait_for("847", 600));
}

TEST_CASE("COMX-35 joysticks (local)", "[comx35][local]") {
  Comx machine("comx35p", {{"expansion", std::string("joysticks")}});
  // SEX 2; R14 = 9000; INP 2; STR 14; INC 14; INP 4; STR 14; SEP 5
  const std::vector<std::uint8_t> program = {1,    'C',  'O',  'M',  'X',  0x80, 0x00, 0x80, 0x0C, 0x80, 0x00, 0xE2,
                                             0xF8, 0x90, 0xBE, 0xF8, 0x00, 0xAE, 0x6A, 0x5E, 0x1E, 0x6C, 0x5E, 0xD5};
  machine.insert("program", program, "sticks.comx");
  machine.start();
  machine.run(30);
  REQUIRE(machine.peek(0x8000) == 0xE2);
  machine.type_text("CALL(@8000)");
  machine.press({"Key Enter", "P1 Up", "P1 Fire", "P2 Left"}, 10, 0);
  CHECK(machine.peek(0x9000) == 0x01);
  CHECK(machine.peek(0x9001) == 0x14); // the second's left, and the first's fire button
}

TEST_CASE("COMX-35 states round-trip and replay (local)", "[comx35][local]") {
  Comx machine;
  machine.insert_file("program", kSoftware / "Games/Space Invaders.comx");
  machine.start();
  machine.run(30);
  machine.type_text("RUN\n");
  cores::testing::check_replay(machine, 401, [&](int frame) -> std::vector<std::string> {
    return (frame / 10) % 3 == 0 ? std::vector<std::string>{"Key Space"} : std::vector<std::string>{};
  });
}

TEST_CASE("COMX-35 states with a disk working round-trip and replay (local)", "[comx35][local]") {
  Comx machine("comx35p", {{"expansion", std::string("box")}});
  machine.insert_file("disk1", kSoftware / "Disks/games.img");
  machine.start();
  machine.type_text("DOS CAT\n");
  cores::testing::check_replay(machine, 201, [](int /*frame*/) { return std::vector<std::string>{}; });
}

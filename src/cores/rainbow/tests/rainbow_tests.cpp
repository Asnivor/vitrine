// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const std::filesystem::path kDisks = kLocalData / "pcrel/rainbow";
constexpr int kToMenu = 1560;    // the 100-B's self-test
constexpr int kToMenuOfA = 960;  // the 100-A's
constexpr int kDosStarts = 1150; // from the menu until it asks for the date

// The characters on the screen, in the order of its memory, with those of older lines that are still there.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int address = 0; address < 0x1000; ++address) {
    const int character = machine.peek(static_cast<std::uint16_t>(address), "Video RAM");
    text.push_back(character >= ' ' && character < 0x7F ? static_cast<char>(character) : ' ');
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view words) { return screen(machine).find(words) != std::string::npos; }

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "rainbow");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

// MS-DOS from drive A, past its questions.
void start_dos(TestMachine& machine, const char* disk = "msdos211-msdos211.img") {
  machine.insert_file("drive_a", kDisks / disk);
  machine.run(kToMenu);
  type(machine, "a", kDosStarts);
  type(machine, "\n~60\n", 160);
}

int loudest(TestMachine& machine, int frames) {
  int loudest = 0;
  for (int frame = 0; frame < frames; ++frame) {
    machine.run(1);
    for (const int sample : machine.session().core().audio().samples) {
      loudest = std::max(loudest, std::abs(sample));
    }
  }
  return loudest;
}

std::vector<std::string> keys(int frame) {
  return frame % 10 < 4 ? std::vector<std::string>{"Key X"} : std::vector<std::string>{};
}

} // namespace

TEST_CASE("Rainbow: every model passes its self-test and shows its menu", "[rainbow][local]") {
  struct Model {
    const char* name;
    const char* version;
    int frames;
  };
  for (const Model& model :
       {Model{"100a", "04.03.11A", kToMenuOfA}, Model{"100b", "05.03", kToMenu}, Model{"190", "05.05A", 1800}}) {
    INFO(model.name);
    TestMachine machine("rainbow", model.name);
    machine.run(model.frames);
    INFO(screen(machine));
    CHECK(shows(machine, model.version));
    CHECK(shows(machine, "start from Drive A"));
    CHECK_FALSE(shows(machine, "Message"));
  }
}

TEST_CASE("Rainbow: CP/M starts on the first machine with 64K, and lists its disk", "[rainbow][local]") {
  TestMachine machine("rainbow", "100a", {{"memory", std::string("64")}});
  machine.insert_file("drive_a", kDisks / "cpm8021-cpmv21.td0");
  machine.run(kToMenuOfA);
  type(machine, "a", 700);
  type(machine, "dir\n", 400);
  INFO(screen(machine));
  CHECK(shows(machine, "CP/M-86/80 Version V2.10"));
  CHECK(shows(machine, "PIP"));
  type(machine, "format\n", 300);
  CHECK(shows(machine, "Cannot run .COM file on 64K system"));
}

TEST_CASE("Rainbow: CP/M runs a program for the Z80 beside those for the 8088", "[rainbow][local]") {
  TestMachine machine("rainbow", "100a");
  machine.insert_file("drive_a", kDisks / "cpm8021-cpmv21.td0");
  machine.run(kToMenuOfA);
  type(machine, "a", 700);
  type(machine, "format\n", 500);
  INFO(screen(machine));
  CHECK(shows(machine, "Diskette formatting program"));
}

TEST_CASE("Rainbow: MS-DOS formats a disk, writes it, and another machine reads it", "[rainbow][local]") {
  std::vector<std::uint8_t> written;
  {
    TestMachine machine("rainbow", "100b");
    machine.insert("drive_b", std::vector<std::uint8_t>(409600), "blank.img");
    start_dos(machine);
    type(machine, "format b:\n~500\n~4300\n~300n~150copy debug.com b:\n", 6000);
    INFO(screen(machine));
    CHECK(shows(machine, "1 File(s) copied"));
    machine.run(200);
    const auto disk = machine.session().core().service<emu::MediaBay>()->written(machine.slot("drive_b"), 0);
    REQUIRE(disk.has_value());
    written = disk->image;
  }
  TestMachine machine("rainbow", "100b");
  machine.insert("drive_b", written, "written.img");
  start_dos(machine);
  type(machine, "dir b:\n", 500);
  INFO(screen(machine));
  CHECK(shows(machine, "DEBUG    COM"));
}

TEST_CASE("Rainbow: MS-DOS starts from the hard disk", "[rainbow][local]") {
  TestMachine machine("rainbow", "100b", {{"hard_disk", std::string("fitted")}});
  machine.insert_file("hard_disk", kDisks / "windows103-hd.img");
  machine.run(kToMenu);
  type(machine, "w~500{Key 2}~60\n", 1300);
  type(machine, "\n~60\n~100dir e:\n", 700);
  INFO(screen(machine));
  CHECK(shows(machine, "COMMAND  COM"));
}

TEST_CASE("Rainbow: Digital's Windows runs with the graphics option and a mouse", "[rainbow][local]") {
  TestMachine machine("rainbow", "100b",
                      {{"hard_disk", std::string("fitted")},
                       {"graphics", std::string("fitted")},
                       {"modem_port", std::string("mouse")},
                       {"memory", std::string("640")}});
  machine.insert_file("hard_disk", kDisks / "windows103-hd.img");
  start_dos(machine, "msdos31b-msdos31b.td0");
  type(machine, "e:\n~30cd \\win\n~60win\n", 2400);

  // The pointer comes down from the middle, where the window is empty.
  const auto before = machine.picture();
  const auto axis = machine.session().controller().find_axis("Mouse X");
  REQUIRE(axis.has_value());
  for (int frame = 0; frame < 32; ++frame) {
    auto input = machine.session().make_input();
    input.set_axis(*axis, -10);
    machine.session().run_frame(input);
  }
  machine.run(60);
  const auto after = machine.picture();
  REQUIRE(before.size() == after.size());
  CHECK(before != after);
  auto shades = after;
  std::ranges::sort(shades);
  CHECK(std::ranges::distance(shades.begin(), std::ranges::unique(shades).begin()) == 2);

  // It is over Notepad's name now: two clicks start it.
  type(machine, "{Mouse Left*5}~5{Mouse Left*5}", 1500);
  CHECK(machine.picture() != after);
  check_replay(machine, 60, keys);
}

TEST_CASE("Rainbow: the bell sounds once at the start, and all controls are there", "[rainbow][local]") {
  TestMachine machine("rainbow", "100b");
  CHECK(loudest(machine, kToMenu) > 200); // when the terminal is ready
  CHECK(loudest(machine, 10) == 0);
  check_controls(machine);
}

TEST_CASE("Rainbow: a state goes on as the machine did, in its test and at its menu", "[rainbow][local]") {
  TestMachine machine("rainbow", "100b", {{"graphics", std::string("fitted")}, {"hard_disk", std::string("fitted")}});
  machine.run(700); // the self-test, with a recording on its way to the disk controller or thereabouts
  check_replay(machine, 120, keys);
  machine.run(1000);
  check_replay(machine, 60, keys);
}

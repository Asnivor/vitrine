// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The RX-78: its monitor and BASIC start, BASIC calculates, every kind of cartridge finds its place and plays, tapes
// load in real time and accelerated, a program saved loads again, the printer gets its bytes and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "japanz80/rx78";
constexpr int kStartFrames = 120;
// The ROM keeps the text it has shown, 30 characters to a line.
constexpr std::uint16_t kText = 0xE8BE;
constexpr int kColumns = 30;
constexpr int kLines = 23;

void type(TestMachine& machine, std::string_view text) {
  struct Shifted {
    char character;
    const char* key;
  };
  constexpr std::array<Shifted, 5> kShifted = {
      {{'"', "Key 2"}, {'=', "Key -"}, {'+', "Key ;"}, {'*', "Key :"}, {'?', "Key /"}}};
  for (const char character : text) {
    const auto shifted = std::ranges::find(kShifted, character, &Shifted::character);
    if (character == '\n') {
      machine.press({"Key Return"}, 6, 6);
    } else if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", shifted->key, 6, 6);
    } else {
      machine.type(std::string(1, character), 6, 6);
    }
  }
}

std::string screen(TestMachine& machine) {
  std::string text;
  for (const std::uint8_t character : machine.memory(kText, kColumns * kLines)) {
    text += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void start_basic(TestMachine& machine) {
  machine.run(kStartFrames);
  if (!shows(machine, "BS-BASIC") && !shows(machine, "Ready")) {
    SKIP("Local firmware is missing: rx78.basic");
  }
}

std::set<std::uint32_t> colours(TestMachine& machine) {
  const auto video = machine.session().core().video();
  std::set<std::uint32_t> found;
  for (int index = 0; index < video.height * video.pitch; ++index) {
    found.insert(video.pixels[index]);
  }
  return found;
}

const emu::TapeDeckStatus& deck(TestMachine& machine) {
  return *machine.session().core().service<emu::TapeDeckStatus>();
}

} // namespace

TEST_CASE("RX-78 starts in its monitor without BASIC (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78", {{"basic", false}});
  machine.run(kStartFrames);
  // it offers "L", to load a tape, which has to be rubbed out
  machine.press({"Key Inst Del"}, 6, 6);
  type(machine, "D0000 0008\n");
  machine.run(20);
  // the ROM's first bytes in the monitor's dump
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string byte;
  byte += kDigits[machine.peek(1) >> 4];
  byte += kDigits[machine.peek(1) & 0x0F];
  INFO(screen(machine));
  CHECK(shows(machine, byte));
  CHECK(machine.lit_pixels() > 300);
}

TEST_CASE("RX-78 BASIC calculates (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78");
  start_basic(machine);
  type(machine, "PRINT 6*7+1000\n");
  machine.run(20);
  INFO(screen(machine));
  CHECK(shows(machine, " 1042"));
  CHECK(shows(machine, "32584 Bytes"));
  // white and red on blue
  CHECK(colours(machine) == std::set<std::uint32_t>{0xFF0000FFu, 0xFFFFFFFFu, 0xFFFF0000u});
  cores::testing::check_controls(machine);
}

TEST_CASE("RX-78 BASIC without the RAM expansion (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78", {{"expansion", false}});
  start_basic(machine);
  INFO(screen(machine));
  // 20K less
  CHECK(shows(machine, "12104 Bytes"));
}

TEST_CASE("RX-78 picture timing (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78");
  // 262 lines of 1820 ticks of 28.63636 MHz
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(60.0545).epsilon(0.0001));
  start_basic(machine);
  // BASIC's clock TC counts the interrupts of every eighth frame
  const auto count = [&] { return machine.peek(0xE4E8) | machine.peek(0xE4E9) << 8; };
  const int before = count();
  machine.run(80);
  CHECK(count() - before == 10);
}

TEST_CASE("RX-78 cartridges find their place (local)", "[rx78][local]") {
  struct Game {
    const char* file;
    std::uint16_t start;
  };
  // plain, with its halves the other way round, with its first 8K last, short, and two chips for the expansion's place
  constexpr std::array<Game, 6> kGames = {{{"gundam__3128c76-3k1.ic1.bin", 0x2000},
                                           {"abcword__3128h00-3h1.ic1.bin", 0x2000},
                                           {"rengo__3256d53-4b3.ic1.bin", 0x2000},
                                           {"ruptus__ruptus.bin", 0x2000},
                                           {"zerosen__joined.bin", 0x6000},
                                           {"extennis__joined.bin", 0x6000}}};
  for (const Game& game : kGames) {
    DYNAMIC_SECTION(game.file) {
      TestMachine machine("rx78", "rx78");
      machine.insert_file("cartridge", kSoftware / game.file);
      CHECK(machine.peek(game.start) == 0x01);
      machine.run(400);
      CHECK(machine.lit_pixels() > 500);
      // the ROM's own screen is white on black alone, except in the word game
      CHECK(colours(machine).size() > 2);
    }
  }
}

TEST_CASE("RX-78 refuses half a cartridge (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78");
  std::vector<std::uint8_t> half(0x2000, 0x21);
  CHECK_THROWS(machine.insert("cartridge", half, "half.bin"));
  CHECK_THROWS(machine.insert("cartridge", std::vector<std::uint8_t>(0x9001, 0x01), "large.bin"));
}

TEST_CASE("RX-78 a game answers its joystick (local)", "[rx78][local]") {
  // Gundam takes the stick's left for one player, then waits at "Start push FIRE!" for the second button
  int lit[2] = {};
  for (const bool fire : {false, true}) {
    TestMachine machine("rx78", "rx78");
    machine.insert_file("cartridge", kSoftware / "gundam__3128c76-3k1.ic1.bin");
    machine.run(300);
    const int title = machine.lit_pixels();
    machine.press({"P1 Left"}, 20, 180);
    CHECK(machine.lit_pixels() < title / 2); // the table of the scores
    if (fire) {
      machine.press({"P1 Button 2"}, 30, 70);
    } else {
      machine.run(100);
    }
    lit[fire ? 1 : 0] = machine.lit_pixels();
  }
  CHECK(lit[0] != lit[1]);
}

TEST_CASE("RX-78 tapes load, accelerated or not (local)", "[rx78][local]") {
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("rx78", "rx78", {{"accelerate", accelerate}});
    start_basic(machine);
    machine.insert_file("tape", kSoftware / "graphmaths__graphmaths.wav");
    type(machine, "MON\nL\nGRM\n");
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return shows(machine, "LOADING GRM"); }, 4000));
    REQUIRE(machine.run_until([&] { return !deck(machine).playing(); }, 9000));
    const std::size_t index = accelerate ? 1 : 0;
    frames[index] = machine.session().core().counters().frame - start;
    machine.run(10);
    INFO(screen(machine));
    CHECK_FALSE(shows(machine, "ERROR"));
    loaded[index] = machine.memory(0xB000, 0x2D00); // below the stack and the clock, which differ
  }
  const bool same = loaded[0] == loaded[1];
  CHECK(same);
  CHECK(frames[1] * 3 < frames[0] * 2);
}

TEST_CASE("RX-78 a game on tape starts itself (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78");
  start_basic(machine);
  machine.insert_file("tape", kSoftware / "yellowcab__yellowcab.wav");
  type(machine, "MON\nL\n\n");
  machine.press({"Play Tape"}, 1, 0);
  REQUIRE(machine.run_until([&] { return deck(machine).playing(); }, 50));
  REQUIRE(machine.run_until([&] { return !deck(machine).playing(); }, 9000));
  machine.run(120);
  // its title: dim yellow and grey on dark blue
  CHECK(colours(machine).contains(0xFF00007Fu));
  CHECK(colours(machine).contains(0xFF7F7F00u));
}

TEST_CASE("RX-78 programs saved to tape load again (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78");
  start_basic(machine);
  type(machine, "10 PRINT 6*7+500\n");
  machine.press({"Record Tape"}, 1, 0);
  type(machine, "SAVE \"T\"\n");
  machine.run(1800);
  machine.press({"Stop Tape"}, 1, 4);
  type(machine, "NEW\n");
  machine.press({"Rewind Tape"}, 1, 4);
  type(machine, "LOAD\n");
  machine.press({"Play Tape"}, 1, 0);
  machine.run_until([&] { return !deck(machine).playing(); }, 3000);
  machine.run(10);
  type(machine, "RUN\n");
  machine.run(20);
  INFO(screen(machine));
  CHECK(shows(machine, " 542"));
}

TEST_CASE("RX-78 printer (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78");
  start_basic(machine);
  type(machine, "PRINT/P \"AB\"");
  auto input = machine.session().make_input();
  input.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  std::string printed;
  for (int frame = 0; frame < 30; ++frame) {
    machine.session().run_frame(input);
    for (const std::uint8_t byte : machine.session().core().service<emu::Printer>()->printed()) {
      printed += static_cast<char>(byte);
    }
  }
  INFO(screen(machine));
  CHECK(printed.starts_with("AB\r"));
}

TEST_CASE("RX-78 states replay (local)", "[rx78][local]") {
  TestMachine machine("rx78", "rx78");
  SECTION("BASIC") {
    cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
      if (frame > 120 && frame % 12 < 6) {
        return {frame % 24 < 12 ? "Key A" : "Key Return"};
      }
      return {};
    });
  }
  SECTION("a game") {
    machine.insert_file("cartridge", kSoftware / "ultraman__364_c85-3j1.ic1.bin");
    cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
      if (frame > 150 && frame % 20 < 10) {
        return {frame % 40 < 20 ? "P1 Right" : "P1 Button 1"};
      }
      return {};
    });
  }
}

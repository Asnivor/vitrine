// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SMC-777: its ROM asks for a disk, the system and BASIC start and work, games of every kind of disk run, the
// palette board is there or not, a program saved to disk or tape loads again, the kanji ROM is read, the keyboard's
// processor answers and states replay.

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

const std::filesystem::path kSoftware = cores::testing::kLocalData / "japanz80/smc777";
constexpr int kColumns = 40;
constexpr int kLines = 25;
constexpr int kSystemFrames = 900;

void type(TestMachine& machine, std::string_view text) {
  struct Shifted {
    char character;
    const char* key;
  };
  constexpr std::array<Shifted, 6> kShifted = {
      {{':', "Key ;"}, {'"', "Key '"}, {'+', "Key ="}, {'*', "Key 8"}, {'(', "Key 9"}, {')', "Key 0"}}};
  for (const char character : text) {
    const auto shifted = std::ranges::find(kShifted, character, &Shifted::character);
    if (character == '\n') {
      machine.press({"Key Return"}, 4, 4);
    } else if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", shifted->key);
    } else {
      machine.type(std::string(1, character));
    }
  }
}

// The text of the 40-column screen, the first page's.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int index = 0; index < kColumns * kLines; ++index) {
    const std::uint8_t character = machine.peek(static_cast<std::uint16_t>(index * 2), "Text");
    text += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

std::set<std::uint32_t> colours(TestMachine& machine) {
  const auto video = machine.session().core().video();
  std::set<std::uint32_t> found;
  for (int index = 0; index < video.height * video.pitch; ++index) {
    found.insert(video.pixels[index]);
  }
  return found;
}

void start_basic(TestMachine& machine) {
  machine.insert_file("disk1", kSoftware / "sys11j__system 11.1dd");
  machine.run(kSystemFrames);
  type(machine, "BASIC\n");
  const bool started = machine.run_until([&] { return shows(machine, "Ready"); }, 900);
  INFO(screen(machine));
  REQUIRE(started);
  machine.run(30);
}

} // namespace

TEST_CASE("SMC-777 asks for a disk (local)", "[smc777][local]") {
  for (const char* model : {"smc777", "smc777c"}) {
    TestMachine machine("smc777", model);
    // 262 lines of 1024 dots of 16.1119 MHz
    CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(60.055).epsilon(0.0001));
    machine.run(600); // it waits 5.6 s for a drive to be ready
    INFO(screen(machine));
    CHECK(shows(machine, "Insert"));
    CHECK(machine.lit_pixels() > 100);
    cores::testing::check_controls(machine);
  }
}

TEST_CASE("SMC-777 BASIC calculates (local)", "[smc777][local]") {
  TestMachine machine("smc777", "smc777c");
  start_basic(machine);
  type(machine, "PRINT 6*7+1000\n");
  machine.run(30);
  INFO(screen(machine));
  CHECK(shows(machine, "print 6*7+1000"));
  CHECK(shows(machine, " 1042"));
}

TEST_CASE("SMC-777 software runs from disk (local)", "[smc777][local]") {
  struct Game {
    const char* file;
    std::size_t colours;
  };
  // sectors of 1024 bytes, an own loader, the system's menu, one of the palette board's, and a disk of 40 tracks that
  // its loader reads two steps to a track
  constexpr std::array<Game, 6> kGames = {{{"choplift__choplifter.1dd", 6},
                                           {"strizbh__strizbh.1dd", 5},
                                           {"comp1__compilation 1.1dd", 5},
                                           {"dragon__dragon.1dd", 5},
                                           {"zebloc2__develop.1dd", 4},
                                           {"yakyuuky__yakyuu-kyou (smc-777) [fd].d88", 2}}};
  for (const Game& game : kGames) {
    DYNAMIC_SECTION(game.file) {
      TestMachine machine("smc777", "smc777c");
      machine.insert_file("disk1", kSoftware / game.file);
      machine.run(2400);
      CHECK(colours(machine).size() >= game.colours);
      CHECK(machine.lit_pixels() > 2000);
    }
  }
}

TEST_CASE("SMC-777 runs a program from drive 2 under CP/M (local)", "[smc777][local]") {
  TestMachine machine("smc777", "smc777c");
  machine.insert_file("disk1", kSoftware / "cpm22__cpm22.imd");
  machine.insert_file("disk2", kSoftware / "SMC-777__Cross Chase (2021-05-13)(Caruso, Fabrizio)[turn-based].dsk");
  machine.run(1500);
  type(machine, "B:\n");
  machine.run(100);
  type(machine, "XCSMC777\n");
  machine.run(500);
  std::string text; // 80 columns
  for (int index = 0; index < 80 * kLines; ++index) {
    const std::uint8_t character = machine.peek(static_cast<std::uint16_t>(index), "Text");
    text += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  INFO(text);
  CHECK(text.find("Lure the enemies") != std::string::npos);
}

TEST_CASE("SMC-777 palette board (local)", "[smc777][local]") {
  // Dragon's Alphabet sets colours that the plain machine doesn't have.
  constexpr std::uint32_t kBackground = 0xFF003333u;
  for (const bool board : {false, true}) {
    TestMachine machine("smc777", board ? "smc777c" : "smc777");
    machine.insert_file("disk1", kSoftware / "dragon__dragon.1dd");
    machine.run(1200);
    CHECK(colours(machine).contains(kBackground) == board);
  }
}

TEST_CASE("SMC-777 saves a program to disk (local)", "[smc777][local]") {
  TestMachine machine("smc777", "smc777c");
  start_basic(machine);
  type(machine, "10 PRINT 111*3\nSAVE \"TRY\"\n");
  machine.run(400);
  INFO(screen(machine));
  CHECK_FALSE(shows(machine, "Error"));
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const auto saved = bay->written(machine.slot("disk1"), 0);
  REQUIRE(saved.has_value());
  CHECK(saved->extension == "d88");

  TestMachine second("smc777", "smc777c");
  second.insert("disk1", saved->image, "saved.d88");
  second.run(kSystemFrames);
  type(second, "BASIC\n");
  REQUIRE(second.run_until([&] { return shows(second, "Ready"); }, 900));
  second.run(30);
  type(second, "LOAD \"TRY\"\n");
  second.run(300);
  type(second, "RUN\n");
  second.run(60);
  INFO(screen(second));
  CHECK(shows(second, " 333"));
}

TEST_CASE("SMC-777 saves to tape and loads again, hurried or not (local)", "[smc777][local]") {
  // S-OS SWORD has the commands; Sony's own system only converts cassettes to disks.
  constexpr std::uint16_t kFirst = 0x5000;
  constexpr int kSize = 0x400;
  const auto start = [](TestMachine& machine) {
    machine.insert_file("disk1", kSoftware / "sos22__s-os sword monitor 2.0.1dd");
    machine.run(1000);
    machine.press({"Key Cap Lock"}); // it knows capitals only
    machine.run(20);
  };
  const auto expected = [](int index) { return static_cast<std::uint8_t>(index * 7 + (index >> 8)); };
  std::vector<std::uint8_t> image;
  {
    TestMachine machine("smc777", "smc777c");
    start(machine);
    auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
    REQUIRE(ram != nullptr);
    for (int index = 0; index < kSize; ++index) {
      ram->poke(static_cast<std::uint64_t>(kFirst + index), expected(index));
    }
    machine.insert("tape", machine.session().core().service<emu::TapeDeckStatus>()->blank_tape()->image, "blank.csw");
    machine.press({"Record Tape"});
    type(machine, "S T:TEST:5000:53FF:5000\n");
    REQUIRE(machine.run_until([&] { return shows(machine, "Complete"); }, 1500));
    machine.run(60);
    const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
    REQUIRE(written.has_value());
    image = written->image;
  }
  std::array<int, 2> frames{};
  for (const bool hurried : {false, true}) {
    TestMachine machine("smc777", "smc777c", {{"accelerate", hurried}});
    start(machine);
    machine.insert("tape", image, "saved.csw");
    type(machine, "L T:TEST\n");
    machine.press({"Play Tape"});
    int& taken = frames[hurried ? 1 : 0];
    const std::uint16_t last = kFirst + kSize - 1;
    while (machine.peek(last, "RAM") != expected(kSize - 1) && taken < 1500) {
      machine.run(1);
      ++taken;
    }
    int wrong = 0;
    for (int index = 0; index < kSize; ++index) {
      wrong += machine.peek(static_cast<std::uint16_t>(kFirst + index), "RAM") != expected(index) ? 1 : 0;
    }
    INFO(screen(machine));
    CHECK(wrong == 0);
  }
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("SMC-777 kanji ROM (local)", "[smc777][local]") {
  if (!std::filesystem::exists(cores::testing::kLocalData / "firmware/smc777/kanjirom.dat")) {
    SKIP("The kanji ROM is missing");
  }
  TestMachine machine("smc777", "smc777c");
  machine.run(400);
  // the character &3021, read as BASIC does: its code to the two ports, then its lines with the number in B
  constexpr std::array<std::uint8_t, 25> kProgram = {0xF3, 0x01, 0x7E, 0x00, 0x3E, 0xB0, 0xED, 0x79, 0x3E,
                                                     0x21, 0xD3, 0x7F, 0x21, 0x00, 0xD0, 0x3E, 0x20, 0xED,
                                                     0xA2, 0x04, 0x04, 0x3D, 0x20, 0xF9, 0x76};
  auto& core = machine.session().core();
  auto* ram = core.service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(ram != nullptr);
  for (std::size_t index = 0; index < kProgram.size(); ++index) {
    ram->poke(0xC000 + index, kProgram[index]);
  }
  REQUIRE(core.service<emu::Debuggable>()->set_register("PC", 0xC000));
  machine.run(2);
  // the second line is a stroke from end to end
  CHECK(machine.peek(0xD001, "RAM") == 0x7F);
  CHECK(machine.peek(0xD011, "RAM") == 0xFC);
  CHECK(machine.peek(0xD000, "RAM") == 0x00);
}

TEST_CASE("SMC-777 states replay (local)", "[smc777][local]") {
  TestMachine machine("smc777", "smc777c");
  machine.insert_file("disk1", kSoftware / "strizbh__strizbh.1dd");
  cores::testing::check_replay(machine, 1600, [](int frame) -> std::vector<std::string> {
    if (frame > 900 && frame < 910) {
      return {"Key Return"};
    }
    if (frame > 1000) {
      return {frame / 20 % 2 == 0 ? "P1 Right" : "P1 Up", "P1 Button 1"};
    }
    return {};
  });
}

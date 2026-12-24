// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PEL Orao: both ROMs boot and answer the keyboard, tapes load in real time and accelerated and read back, games
// start, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

constexpr int kStartFrames = 100;
constexpr std::uint16_t kPicture = 0x6000;
constexpr std::uint16_t kLetters = 0xE000; // the monitor's shapes, from the space on
constexpr int kColumns = 32;
constexpr int kRows = 32;

const std::filesystem::path kGames = kLocalData / "eastb/work/tosec/PEL Varazdin Orao - Games (TOSEC-v2014-04-23)";

// True if the picture has `text` somewhere, in the ROM's letters.
bool shows(TestMachine& machine, std::string_view text) {
  const auto shapes = machine.memory(kLetters, 96 * 8);
  const auto picture = machine.memory(kPicture, 0x2000);
  const auto has = [&](int row, int column, char character) {
    for (int line = 0; line < 8; ++line) {
      const auto shape = static_cast<std::size_t>((character - ' ') * 8 + line);
      const auto place = static_cast<std::size_t>((row * 8 + line) * kColumns + column);
      if (shapes[shape] != picture[place]) {
        return false;
      }
    }
    return true;
  };
  const int length = static_cast<int>(text.size());
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column + length <= kColumns; ++column) {
      int matching = 0;
      while (matching < length && has(row, column + matching, text[static_cast<std::size_t>(matching)])) {
        ++matching;
      }
      if (matching == length) {
        return true;
      }
    }
  }
  return false;
}

void type(TestMachine& machine, std::string_view text) {
  static const std::map<char, std::string> kShifted = {{'"', "2"}, {'$', "4"}, {'(', "8"}, {')', "9"}, {'*', ":"}};
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", "Key " + shifted->second, 6, 6);
    } else {
      machine.type(std::string(1, character), 6, 6);
    }
  }
}
void start_basic(TestMachine& machine) {
  machine.run(kStartFrames);
  type(machine, "BC\n");
  machine.run(40);
  type(machine, "\n");
  machine.run(20);
  type(machine, "\n");
  machine.run(40);
}

// A tape with one piece of memory, as the ROM saves it.
std::vector<std::uint8_t> memory_tape(int address, const std::vector<std::uint8_t>& data) {
  std::vector<std::uint8_t> image(360, 0);
  const auto put_word = [&image](std::size_t at, int value) {
    image[at] = static_cast<std::uint8_t>(value & 0xFF);
    image[at + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  const std::string name = "TEST      ";
  const int count = static_cast<int>(data.size()) + 1; // as the ROM writes it in a heading; the block has one more
  put_word(0, 360);
  for (std::size_t index = 0; index < name.size(); ++index) {
    image[3 + index] = static_cast<std::uint8_t>(name[index]);
  }
  image[13] = 'O';
  put_word(14, address);
  put_word(16, count);
  const auto add_leader = [&image] {
    image.insert(image.end(), 256, 0xFF);
    image.push_back(0x7F);
  };
  add_leader();
  image.insert(image.end(), {0x1B, 0x1B, 0x1B, 0x1B, 'O'});
  image.insert(image.end(), name.begin(), name.end());
  image.push_back(0);
  image.insert(image.end(), 4, 0);
  put_word(image.size() - 4, address);
  put_word(image.size() - 2, count);
  image.resize(360 + 257 + 256, 0); // the heading fills a page
  add_leader();
  image.push_back(static_cast<std::uint8_t>((count + 1) & 0xFF));
  image.push_back(static_cast<std::uint8_t>(((count + 1) >> 8) + 1));
  image.insert(image.end(), data.begin(), data.end());
  return image;
}

} // namespace

TEST_CASE("Orao boots and calculates (local)", "[orao][local]") {
  for (const char* model : {"102", "103"}) {
    DYNAMIC_SECTION("Orao " << model) {
      TestMachine machine("orao", model);
      machine.run(kStartFrames);
      CHECK(shows(machine, "*"));
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.08).margin(0.01));
      type(machine, "BC\n");
      for (int question = 0; question < 3; ++question) { // the memory's size, and the 102's lines' length
        machine.run(60);
        type(machine, "\n");
      }
      machine.run(60);
      type(machine, "PRINT 50-8\n");
      CHECK(machine.run_until([&] { return shows(machine, "42"); }, 600));
      CHECK(machine.lit_pixels() > 300);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Orao loads memory from a tape (local)", "[orao][local]") {
  std::vector<std::uint8_t> data;
  for (int index = 0; index < 300; ++index) {
    data.push_back(static_cast<std::uint8_t>(index * 7));
  }
  for (const bool accelerate : {true, false}) {
    DYNAMIC_SECTION((accelerate ? "accelerated" : "in real time")) {
      TestMachine machine("orao", "103", {{"accelerate", accelerate}});
      machine.insert("tape", memory_tape(0x2000, data), "test.tap");
      start_basic(machine);
      type(machine, "LMEM\"\"\n");
      machine.press({"Play Tape"});
      const auto loaded = [&] { return machine.memory(0x2000, data.size()) == data; };
      CHECK(machine.run_until(loaded, accelerate ? 400 : 1500));
    }
  }
}

TEST_CASE("Orao reads back the tape it writes (local)", "[orao][local]") {
  TestMachine machine("orao", "103");
  start_basic(machine);
  type(machine, "10 PRINT 6*7\n");
  type(machine, "SAVE\"A\"");
  machine.press({"Record Tape"});
  type(machine, "\n");
  machine.run(700);
  machine.press({"Stop Tape"});
  type(machine, "NEW\n");
  machine.press({"Rewind Tape"});
  type(machine, "LOAD\"\"\n");
  machine.press({"Play Tape"});
  machine.run(700);
  type(machine, "RUN\n");
  machine.run(30);
  CHECK(shows(machine, "42"));
}

TEST_CASE("Orao plays a game from a tape (local)", "[orao][local]") {
  TestMachine machine("orao", "103");
  machine.insert_file("tape", kGames / "Pac-Man (19xx)(Ivkovic, Sasa)(YU).tap");
  start_basic(machine);
  type(machine, "LOAD\"\"\n");
  machine.press({"Play Tape"});
  machine.run(6000);
  type(machine, "RUN\n");
  machine.run(200);
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("Orao replays from a state (local)", "[orao][local]") {
  TestMachine machine("orao", "103");
  machine.run(kStartFrames);
  cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    return (frame / 5) % 2 == 0 ? std::vector<std::string>{} : std::vector<std::string>{"Key A"};
  });
}

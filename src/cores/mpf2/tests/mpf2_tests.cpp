// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MPF-II and the TK2000: both ROMs boot and answer the keyboard, tapes load in real time and accelerated and read
// back, games and TKDOS start, the disk card is where it should be, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

constexpr int kStartFrames = 110;
constexpr std::uint16_t kSpare = 0x300; // memory that BASIC leaves alone
constexpr std::uint16_t kProgram = 0x4000;

const std::filesystem::path kSoftware = kLocalData / "six502b/mpf2";

void type(TestMachine& machine, std::string_view text) {
  static const std::map<char, std::string> kShifted = {{'"', "2"}, {'*', "0"}, {'(', "8"}, {')', "9"},
                                                       {'-', "I"}, {'=', "O"}, {'+', "P"}};
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", "Key " + shifted->second, 6, 6);
    } else if (character == '\n') {
      machine.press({"Key Return"}, 6, 12);
    } else {
      machine.type(std::string(1, character), 6, 6);
    }
  }
}

void add_chunk(std::vector<std::uint8_t>& image, std::string_view kind, const std::vector<std::uint8_t>& bytes = {}) {
  image.insert(image.end(), kind.begin(), kind.end());
  image.push_back(static_cast<std::uint8_t>(bytes.size() & 0xFF));
  image.push_back(static_cast<std::uint8_t>(bytes.size() >> 8));
  image.insert(image.end(), bytes.begin(), bytes.end());
}
// A piece of a file with its sum: `number` 0 is the heading.
std::vector<std::uint8_t> piece(std::uint8_t number, std::uint8_t last, const std::vector<std::uint8_t>& data) {
  std::vector<std::uint8_t> bytes = {0xD4, 0xC5, 0xD3, 0xD4, 0xA0, 0xA0, last, number};
  bytes.insert(bytes.end(), data.begin(), data.end());
  std::uint8_t sum = 0xFF;
  for (const std::uint8_t value : bytes) {
    sum ^= value;
  }
  bytes.push_back(sum);
  return bytes;
}
// A page of memory at kProgram, as the ROM saves it.
std::vector<std::uint8_t> memory_tape(const std::vector<std::uint8_t>& data) {
  std::vector<std::uint8_t> image = {'C', 'T', 'K', '2'};
  add_chunk(image, "CA");
  add_chunk(image, "CB");
  add_chunk(image, "DA", piece(0, 1, {kProgram & 0xFF, kProgram >> 8, 0xFF, kProgram >> 8}));
  add_chunk(image, "CB");
  add_chunk(image, "DA", piece(1, 1, data));
  return image;
}

} // namespace

TEST_CASE("MPF-II and TK2000 boot and calculate (local)", "[mpf2][local]") {
  for (const char* model : {"MPF-II", "TK2000"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("mpf2", model);
      machine.run(kStartFrames);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.9).margin(0.05));
      type(machine, "POKE 768,(9-3)*7\n");
      CHECK(machine.peek(kSpare) == 42);
      CHECK(machine.lit_pixels() > 300);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("MPF-II with 16K has its picture in the same memory twice (local)", "[mpf2][local]") {
  TestMachine machine("mpf2", "MPF-II", {{"ram", std::string("16")}});
  machine.run(kStartFrames);
  type(machine, "POKE 768,99\n");
  CHECK(machine.peek(kSpare) == 99);
  CHECK(machine.peek(kSpare + 0x4000) == 99);
  CHECK(machine.memory(0x2000, 0x2000) == machine.memory(0xA000, 0x2000));
}

TEST_CASE("TK2000 loads memory from a tape (local)", "[mpf2][local]") {
  std::vector<std::uint8_t> data;
  for (int index = 0; index < 256; ++index) {
    data.push_back(static_cast<std::uint8_t>(index * 7));
  }
  for (const bool accelerate : {true, false}) {
    DYNAMIC_SECTION((accelerate ? "accelerated" : "in real time")) {
      TestMachine machine("mpf2", "TK2000", {{"accelerate", accelerate}});
      machine.insert("tape", memory_tape(data), "test.ct2");
      machine.run(kStartFrames);
      type(machine, "LOADT\n");
      machine.press({"Play Tape"});
      const auto loaded = [&] { return machine.memory(kProgram, data.size()) == data; };
      CHECK(machine.run_until(loaded, accelerate ? 250 : 900));
    }
  }
}

TEST_CASE("MPF-II reads back the tape it writes (local)", "[mpf2][local]") {
  TestMachine machine("mpf2", "MPF-II");
  machine.run(kStartFrames);
  type(machine, "10 POKE 768,6*7\n");
  type(machine, "SAVET \"A\"");
  machine.press({"Record Tape"});
  type(machine, "\n");
  machine.run(900);
  machine.press({"Stop Tape"});
  type(machine, "NEW\n");
  machine.press({"Rewind Tape"});
  type(machine, "LOADT\n");
  machine.press({"Play Tape"});
  machine.run(700);
  type(machine, "RUN\n");
  machine.run(30);
  CHECK(machine.peek(kSpare) == 42);
}

TEST_CASE("TK2000's recorder waits for its motor lead (local)", "[mpf2][local]") {
  TestMachine machine("mpf2", "TK2000", {{"remote", true}});
  machine.insert("tape", memory_tape(std::vector<std::uint8_t>(256, 0x5A)), "test.ct2");
  machine.run(kStartFrames);
  type(machine, "LOADT\n");
  machine.press({"Play Tape"});
  machine.run(400);
  CHECK(machine.peek(kProgram) == 0);
}

TEST_CASE("MPF-II and TK2000 load from the second recorder while MOTOR B is on (local)", "[mpf2][local]") {
  const std::vector<std::uint8_t> data(256, 0x5A);
  for (const char* model : {"MPF-II", "TK2000"}) {
    for (const bool motor : {false, true}) {
      DYNAMIC_SECTION(model << (motor ? " on" : " off")) {
        TestMachine machine("mpf2", model);
        machine.insert("tape2", memory_tape(data), "test.ct2");
        machine.run(kStartFrames);
        type(machine, motor ? "POKE 49239,0\n" : "POKE 49238,0\n");
        type(machine, "LOADT\n");
        machine.press({"Play Tape 2"});
        const auto loaded = [&] { return machine.memory(kProgram, data.size()) == data; };
        CHECK(machine.run_until(loaded, 900) == motor);
      }
    }
  }
}

TEST_CASE("TK2000 plays a game from a tape (local)", "[mpf2][local]") {
  TestMachine machine("mpf2", "TK2000");
  machine.insert_file("tape", kSoftware / "tk2000-games/PuloDoSapo.ct2");
  machine.run(kStartFrames);
  type(machine, "LOADT\n");
  machine.press({"Play Tape"});
  machine.run(1800);
  CHECK(machine.lit_pixels() > 3000);
}

TEST_CASE("TK2000 starts TKDOS and writes to its disk (local)", "[mpf2][local]") {
  TestMachine machine("mpf2", "TK2000");
  machine.insert_file("disk1", kSoftware / "disks/TKDOS2000.dsk");
  machine.run(500);
  type(machine, "10 POKE 768,77\n");
  type(machine, "SAVE TESTE\n");
  machine.run(500);
  type(machine, "NEW\n");
  type(machine, "RUN TESTE\n");
  machine.run(300);
  CHECK(machine.peek(kSpare) == 77);
}

TEST_CASE("MPF-II prints in dots (local)", "[mpf2][local]") {
  TestMachine machine("mpf2", "MPF-II");
  std::size_t rows = 0;
  std::size_t inked = 0;
  machine.session().set_printer_dots_sink([&](int width, std::span<const std::uint8_t> dots) {
    REQUIRE(width == 280);
    rows += dots.size() / 35;
    inked += static_cast<std::size_t>(std::ranges::count_if(dots, [](std::uint8_t value) { return value != 0; }));
  });
  machine.run(kStartFrames);
  type(machine, "PRTON\n");
  machine.run(60);
  rows = 0;
  type(machine, "PRINT 88\n");
  machine.run(120);
  CHECK(rows % 8 == 0); // whole lines of letters
  CHECK(rows >= 16);
  CHECK(inked > 20);
}

TEST_CASE("TK2000's disk card (local)", "[mpf2][local]") {
  constexpr std::uint16_t kCard = 0xC100;
  constexpr std::uint8_t kLdxImmediate = 0xA2; // the start-up program's first byte
  TestMachine fitted("mpf2", "TK2000", {{"disk_card", std::string("fitted")}});
  fitted.run(2);
  CHECK(fitted.peek(kCard) == kLdxImmediate);
  TestMachine automatic("mpf2", "TK2000");
  automatic.run(2);
  CHECK(automatic.peek(kCard) != kLdxImmediate); // there is no disk in the drive
}

TEST_CASE("TK2000 replays from a state (local)", "[mpf2][local]") {
  TestMachine machine("mpf2", "TK2000", {{"ram", std::string("128")}, {"disk_card", std::string("fitted")}});
  machine.run(kStartFrames);
  cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    return (frame / 5) % 2 == 0 ? std::vector<std::string>{} : std::vector<std::string>{"Key A"};
  });
}

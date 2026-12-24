// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The National JR-200: its ROMs boot and answer the keyboard, tapes load in real time and accelerated and read back,
// games in several parts start themselves, the picture's two kinds of character, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/cjr/cjr.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;
using Bytes = std::vector<std::uint8_t>;

constexpr int kStartFrames = 150;
constexpr std::uint16_t kScreen = 0xC100;
constexpr int kColumns = 32;

const std::filesystem::path kSoftware = kLocalData / "japan68/work/tosec";
const std::filesystem::path kVarious = kSoftware / "Matsushita JR-200 - Various (TOSEC-v2022-06-08)";

std::string line_of(TestMachine& machine, int line) {
  std::string text;
  for (const std::uint8_t code : machine.memory(static_cast<std::uint16_t>(kScreen + line * kColumns), kColumns)) {
    text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : '.';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  for (int line = 0; line < 24; ++line) {
    if (line_of(machine, line).find(text) != std::string::npos) {
      return true;
    }
  }
  return false;
}

void type(TestMachine& machine, std::string_view text) {
  static const std::map<char, std::string> kShifted = {{'"', "2"}, {'$', "4"}, {'(', "8"}, {')', "9"},
                                                       {'*', ":"}, {'=', "-"}, {'+', ";"}};
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", "Key " + shifted->second);
    } else if (character == '\n') {
      machine.press({"Key Return"}, 4, 8);
    } else if (character == ' ') {
      machine.press({"Key Space"});
    } else {
      const bool letter = character >= 'a' && character <= 'z';
      const char key = letter ? static_cast<char>(character - 'a' + 'A') : character;
      machine.press({"Key " + std::string(1, key)});
    }
  }
}

void add_block(Bytes& tape, std::uint8_t number, std::uint16_t address, const Bytes& data) {
  Bytes block = {0x02, 0x2A, number, static_cast<std::uint8_t>(data.size()), static_cast<std::uint8_t>(address >> 8),
                 static_cast<std::uint8_t>(address & 0xFF)};
  block.insert(block.end(), data.begin(), data.end());
  int sum = 0;
  for (const std::uint8_t value : block) {
    sum += value;
  }
  block.push_back(static_cast<std::uint8_t>(sum));
  tape.insert(tape.end(), block.begin(), block.end());
}

// 300 bytes of machine code at 3000h that begin with an RTS.
Bytes test_program() {
  Bytes data = {0x39};
  while (data.size() < 300) {
    data.push_back(static_cast<std::uint8_t>(data.size() * 13));
  }
  return data;
}
Bytes test_tape(std::uint8_t speed) {
  Bytes header(26, 0xFF);
  std::fill_n(header.begin(), 16, std::uint8_t{0});
  header[0] = 'T';
  header[16] = 1;
  header[17] = speed;
  const auto data = test_program();
  Bytes tape;
  add_block(tape, 0, 0xFFFF, header);
  add_block(tape, 1, 0x3000, {data.begin(), data.begin() + 256});
  add_block(tape, 2, 0x3100, {data.begin() + 256, data.end()});
  tape.insert(tape.end(), {0x02, 0x2A, 0xFF, 0xFF, 0x31, 0x2C});
  return tape;
}

// A program kept as several files, as the one tape they were.
Bytes joined(const std::filesystem::path& folder, std::initializer_list<const char*> names) {
  Bytes tape;
  for (const char* name : names) {
    if (!std::filesystem::exists(folder / name)) {
      SKIP("Local software is missing: " << (folder / name).string());
    }
    const auto part = cores::testing::read_file(folder / name);
    tape.insert(tape.end(), part.begin(), part.end());
  }
  return tape;
}

} // namespace

TEST_CASE("JR-200 boots and calculates (local)", "[jr200][local]") {
  for (const char* model : {"jr200", "jr200u"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("jr200", model);
      machine.run(kStartFrames);
      CHECK(shows(machine, "JR BASIC 5.0"));
      CHECK(shows(machine, "Free Bytes 30716"));
      CHECK(shows(machine, "Ready"));
      type(machine, "print 6*7\n");
      machine.run(20);
      CHECK(shows(machine, " 42 "));
      CHECK(machine.lit_pixels() > 500);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(60.05).margin(0.01));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("JR-200's keyboard has BASIC's words, graphics and kana (local)", "[jr200][local]") {
  TestMachine machine("jr200", "jr200");
  machine.run(kStartFrames);
  machine.press({"Key Ctrl", "Key P"}, 4, 20);
  machine.press_shifted("Key Shift", "Key A");
  machine.press({"Key Graph On"});
  machine.press({"Key 1"});
  machine.press({"Key Kana"});
  machine.press({"Key 3"});
  machine.press({"Key Graph Off"});
  machine.press({"Key B"});
  const auto screen = machine.memory(kScreen, 24 * kColumns);
  const Bytes typed = {'P', 'R', 'I', 'N', 'T', ' ', 'A', 0x81, 0xB1, 'b'};
  CHECK(std::search(screen.begin(), screen.end(), typed.begin(), typed.end()) != screen.end());
  machine.press({"Key C"}, 60, 4); // it repeats
  CHECK(shows(machine, "bccc"));
}

TEST_CASE("JR-200 loads machine code from a tape (local)", "[jr200][local]") {
  const auto program = test_program();
  for (const std::uint8_t speed : {std::uint8_t{0}, std::uint8_t{1}}) {
    for (const bool accelerate : {true, false}) {
      DYNAMIC_SECTION((speed == 0 ? 2400 : 600) << " baud, " << (accelerate ? "accelerated" : "in real time")) {
        TestMachine machine("jr200", "jr200", {{"accelerate", accelerate}});
        machine.insert("tape", test_tape(speed), "test.cjr");
        machine.run(kStartFrames);
        machine.press({"Play Tape"}); // the machine starts the motor
        type(machine, "mload\n");
        const auto loaded = [&] { return machine.memory(0x3000, program.size()) == program; };
        CHECK(machine.run_until(loaded, accelerate ? 400 : 1200));
        machine.run(60);
        type(machine, "a=usr($3000)\nprint 6*7\n");
        machine.run(20);
        CHECK(shows(machine, " 42 "));
      }
    }
  }
}

TEST_CASE("JR-200 reads back the tapes it writes (local)", "[jr200][local]") {
  for (const char* speed : {"600", "2400"}) {
    DYNAMIC_SECTION(speed) {
      TestMachine machine("jr200", "jr200", {{"tape_speed", std::string(speed)}});
      machine.run(kStartFrames);
      type(machine, "10 print 6*7\n");
      machine.press({"Record Tape"});
      type(machine, "save \"a\"\n");
      machine.run(900);
      machine.press({"Stop Tape"});
      type(machine, "new\n");
      machine.press({"Rewind Tape"});
      machine.press({"Play Tape"});
      type(machine, "load\n");
      machine.run(900);
      type(machine, "run\n");
      machine.run(20);
      CHECK(shows(machine, " 42 "));
    }
  }
}

TEST_CASE("JR-200's picture has characters, the user's and blocks (local)", "[jr200][local]") {
  TestMachine machine("jr200", "jr200");
  machine.run(kStartFrames);
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(memory != nullptr);
  const std::uint32_t last = kScreen + 23 * kColumns;
  memory->poke(last, 0x21);
  memory->poke(last + 0x400, 0x40 | 0x0A); // the user's 21h, red on blue
  for (std::uint32_t row = 0; row < 8; ++row) {
    memory->poke(0xC008 + row, 0xF0);
  }
  memory->poke(last + 1, 0x14);          // green, red
  memory->poke(last + 0x401, 0x80 | 0x39); // blue, white
  machine.run(2);
  const auto video = machine.session().core().video();
  const auto at = [&](int x, int y) {
    return video.pixels[static_cast<std::ptrdiff_t>(24 + 23 * 8 + y) * video.pitch + 24 + x];
  };
  CHECK(at(0, 0) == 0xFFFF0000);
  CHECK(at(4, 7) == 0xFF0000FF);
  CHECK(at(8, 3) == 0xFF00FF00);
  CHECK(at(12, 0) == 0xFFFF0000);
  CHECK(at(8, 4) == 0xFF0000FF);
  CHECK(at(15, 7) == 0xFFFFFFFF);
}

TEST_CASE("JR-200 plays games in several parts (local)", "[jr200][local]") {
  TestMachine machine("jr200", "jr200u");
  SECTION("Demon Dodge starts itself in a pause of its tape") {
    machine.insert("tape", joined(kVarious / "Demon Dodge (19xx)(-)", {"A_24.CJR", "B_24.cjr"}), "demon.cjr");
    machine.run(kStartFrames);
    machine.press({"Play Tape"});
    type(machine, "mload\n");
    // "PRESS" of "PRESS ANY KEY", in characters of its own
    const std::vector<std::uint8_t> press = {0x88, 0x82, 0x7F, 0x7D, 0x7D};
    CHECK(machine.run_until([&] { return machine.memory(0xC3EA, press.size()) == press; }, 4000));
  }
  SECTION("Vortex has a loader in BASIC and three parts") {
    machine.insert("tape", joined(kVarious / "Vortex (19xx)(-)", {"A_24.CJR", "B_24.CJR", "C_24.cjr", "D_24.CJR"}),
                   "vortex.cjr");
    machine.run(kStartFrames);
    machine.press({"Play Tape"});
    type(machine, "load\n");
    machine.run(300);
    type(machine, "run\n");
    CHECK(machine.run_until([&] { return shows(machine, "ENTER STARTING PHASE"); }, 4000));
  }
}

TEST_CASE("JR-200 plays a game from a tape (local)", "[jr200][local]") {
  TestMachine machine("jr200", "jr200");
  machine.insert_file("tape", kSoftware / "Matsushita JR-200 - Games - [CJR] (TOSEC-v2022-06-08)" /
                                  "Ascend (2022-04-02)(Inufuto)(JP)/Ascend (2022-04-02)(Inufuto)(JP).cjr");
  machine.run(kStartFrames);
  machine.press({"Play Tape"});
  type(machine, "mload\n");
  machine.run(1300);
  type(machine, "a=usr($0900)\n");
  machine.run(120);
  CHECK(shows(machine, "HI-SCORE"));
}

TEST_CASE("JR-200 replays from a state (local)", "[jr200][local]") {
  TestMachine machine("jr200", "jr200");
  machine.run(kStartFrames);
  cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    return (frame / 5) % 2 == 0 ? std::vector<std::string>{} : std::vector<std::string>{"Key A"};
  });
}

TEST_CASE("JR-200 replays from a state while a tape loads (local)", "[jr200][local]") {
  TestMachine machine("jr200", "jr200");
  machine.insert("tape", test_tape(0), "test.cjr");
  machine.run(kStartFrames);
  machine.press({"Play Tape"});
  type(machine, "mload\n");
  machine.run(100);
  cores::testing::check_replay(machine, 200, [](int) { return std::vector<std::string>{}; });
}

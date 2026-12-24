// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The DAI: its picture's list, its sound and paddles, BASIC and the keyboard, cassettes in real time and accelerated,
// games, and states that replay.

#include "cores/dai/video.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/dai_tape/dai_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::dai::Video;
using cores::testing::TestMachine;

const std::filesystem::path kGames = cores::testing::kLocalData / "oddities/software";
constexpr int kStartFrames = 150; // until the ROM's greeting waits for a key

// Types on the machine's keys, with the shifted characters the tests need.
void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!\"#$%&'()*+=<>?";
  constexpr std::string_view kKeys = "123456789:;-,./";
  for (const char character : text) {
    const std::size_t shifted = kShifted.find(character);
    if (shifted != std::string_view::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kKeys[shifted], 4, 4);
    } else {
      machine.type(std::string(1, character), 4, 4);
    }
  }
}

// The text on BASIC's screen, whose lines are 134 bytes apart from &BFEF down.
std::string screen_text(TestMachine& machine) {
  constexpr int kFirstLine = 0xBFEF;
  constexpr int kLineBytes = 0x86;
  constexpr int kRows = 24;
  constexpr int kColumns = 66;
  std::string text;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const std::uint8_t code =
          machine.peek(static_cast<std::uint16_t>(kFirstLine - row * kLineBytes - 2 - column * 2));
      text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen_text(machine).find(text) != std::string::npos; }

void start_basic(TestMachine& machine) {
  machine.run(kStartFrames);
  machine.type("\n");
  machine.run(50);
}

// A list with one line of a mode and then blank strips.
struct Picture {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0xC000);
  std::vector<std::uint8_t> characters = std::vector<std::uint8_t>(0x1000);
  int next = 0xBFFF;

  void add(std::uint8_t value) { ram[static_cast<std::size_t>(next--)] = value; }
  // The list starts above what a television shows.
  void skip_hidden_lines() {
    constexpr int kHidden = Video::kLines - Video::kVisibleLines - Video::kPageLines;
    add(static_cast<std::uint8_t>(0x30 | (kHidden - 1)));
    add(0x00);
    add(0x00);
    add(0x00);
  }
  std::vector<std::uint32_t> first_line() {
    Video video(ram, characters, 0xBFFF);
    video.begin_field();
    video.run_to(Video::kLines * Video::kLineClocks);
    return {video.pixels(), video.pixels() + Video::kVisibleWidth};
  }
};

} // namespace

TEST_CASE("DAI picture: four colours, two bits a dot", "[dai]") {
  Picture picture;
  picture.skip_hidden_lines();
  picture.add(0x00); // 88 dots of graphics
  picture.add(0xDF); // register 1 is white
  picture.add(0x00);
  picture.add(0x80); // the first dot is colour 1
  const auto line = picture.first_line();
  constexpr int kBorder = (Video::kVisibleWidth - 1056) / 2;
  CHECK(line[kBorder - 1] == 0xFF000000u);
  CHECK(line[kBorder] == 0xFFFFFFFFu);
  CHECK(line[kBorder + 11] == 0xFFFFFFFFu);
  CHECK(line[kBorder + 12] == 0xFF000000u);
}

TEST_CASE("DAI picture: a background waits for its foreground", "[dai]") {
  Picture picture;
  picture.skip_hidden_lines();
  picture.add(0x80); // 88 dots of sixteen colours
  picture.add(0x40);
  picture.add(0x00); // all background, red
  picture.add(0x03);
  picture.add(0x08); // the fifth dot is white, the background blue
  picture.add(0xF1);
  const auto line = picture.first_line();
  constexpr int kBorder = (Video::kVisibleWidth - 1056) / 2;
  const auto dot = [&](int number) { return line[static_cast<std::size_t>(kBorder + number * 12)]; };
  CHECK(dot(0) == 0xFFFF0000u);
  CHECK(dot(11) == 0xFFFF0000u); // still the background before
  CHECK(dot(12) == 0xFFFFFFFFu);
  CHECK(dot(13) == 0xFF00008Bu);
}

TEST_CASE("DAI picture: a character comes one place late", "[dai]") {
  Picture picture;
  picture.characters[0x41 * 16] = 0x01; // its leftmost dot
  picture.skip_hidden_lines();
  picture.add(0x70); // 66 characters
  picture.add(0xDF);
  picture.add(0x41);
  picture.add(0x00);
  const auto line = picture.first_line();
  constexpr int kBorder = (Video::kVisibleWidth - 1056) / 2;
  CHECK(line[kBorder] == 0xFF000000u);
  CHECK(line[kBorder + 16] == 0xFFFFFFFFu);
  CHECK(line[kBorder + 18] == 0xFF000000u);
}

TEST_CASE("DAI picture: 22 characters take 23 places", "[dai]") {
  Picture picture;
  picture.skip_hidden_lines();
  picture.add(0x50); // 22 characters, a line high
  picture.add(0x40);
  for (int place = 0; place < 23; ++place) {
    picture.add(0x20);
    picture.add(0x00);
  }
  picture.add(0x00); // then graphics
  picture.add(0xDF);
  picture.add(0x00);
  picture.add(0x80);
  Video video(picture.ram, picture.characters, 0xBFFF);
  video.begin_field();
  video.run_to(Video::kLines * Video::kLineClocks);
  constexpr int kBorder = (Video::kVisibleWidth - 1056) / 2;
  CHECK(video.pixels()[Video::kVisibleWidth + kBorder] == 0xFFFFFFFFu);
}

TEST_CASE("DAI: BASIC starts and answers the keyboard (local)", "[dai]") {
  for (const char* memory : {"48", "36", "32", "12", "8"}) {
    CAPTURE(memory);
    TestMachine machine("dai", "dai", {{"ram", std::string(memory)}});
    machine.run(kStartFrames);
    machine.type("\n");
    machine.run(50);
    type(machine, "POKE #400,33\n");
    CHECK(machine.run_until([&] { return machine.peek(0x400) == 33; }, 50));
  }
  TestMachine machine("dai", "dai");
  start_basic(machine);
  type(machine, "PRINT 1234\n");
  INFO(screen_text(machine));
  CHECK(shows(machine, "BASIC"));
  CHECK(shows(machine, "PRINT 1234"));
}

TEST_CASE("DAI: a paddle's place is what BASIC reads (local)", "[dai]") {
  TestMachine machine("dai", "dai");
  start_basic(machine);
  auto input = machine.session().make_input();
  const auto paddle = machine.session().controller().find_axis("Paddle 0");
  REQUIRE(paddle.has_value());
  type(machine, "10 POKE #400,PDL(0):GOTO 10\nRUN\n");
  for (const int place : {0, 100, 255}) {
    input.set_axis(*paddle, place);
    for (int frame = 0; frame < 20; ++frame) {
      machine.session().run_frame(input);
    }
    const int read = machine.peek(0x400);
    CAPTURE(place, read);
    CHECK(std::abs(read - place) <= 4);
  }
}

TEST_CASE("DAI: a .dai file loads, accelerated and not (local)", "[dai]") {
  const auto image = cores::testing::read_file(kGames / "dai/COBRA.dai");
  if (image.empty()) {
    SKIP("Local tape is missing");
  }
  const auto files = devices::dai_tape_files(image);
  REQUIRE(files.size() == 1);
  for (const bool accelerate : {true, false}) {
    CAPTURE(accelerate);
    TestMachine machine("dai", "dai", {{"accelerate", accelerate}});
    start_basic(machine);
    machine.insert("tape", image, "cobra.dai");
    type(machine, "LOAD\n");
    machine.press({"Play Tape"});
    // the program's text ends up where the heap begins, whole
    const bool loaded = machine.run_until(
        [&] {
          const auto memory = machine.memory(0x0000, 0x8000);
          return std::search(memory.begin(), memory.end(), files[0].first.begin(), files[0].first.end()) !=
                 memory.end();
        },
        accelerate ? 1500 : 4000);
    INFO(screen_text(machine));
    CHECK(loaded);
  }
}

TEST_CASE("DAI: states replay (local)", "[dai]") {
  TestMachine machine("dai", "dai");
  start_basic(machine);
  type(machine, "10 MODE 5:SOUND 0 0 15 0 FREQ(440)\n20 NOISE 0 10\n30 FOR X=0 TO 300:DRAW 0,0 X,200 15:NEXT\nRUN\n");
  machine.run(60);
  cores::testing::check_replay(machine, 120, [](int frame) {
    return frame % 20 < 4 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("DAI: every control answers (local)", "[dai]") {
  TestMachine machine("dai", "dai");
  cores::testing::check_controls(machine);
}

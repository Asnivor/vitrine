// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PHC-25: both models boot and calculate, the picture has its timing and its text, the sound chip its pitch, tapes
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

const std::filesystem::path kSoftware = cores::testing::kLocalData / "japanz80/phc25";
constexpr int kStartFrames = 60;
constexpr std::uint16_t kScreen = 0x6000;
constexpr int kColumns = 32;
constexpr int kRows = 16;

void type(TestMachine& machine, std::string_view text) {
  struct Shifted {
    char character;
    const char* key;
  };
  constexpr std::array<Shifted, 8> kShifted = {{{'"', "Key 2"},
                                                {'(', "Key 8"},
                                                {')', "Key 9"},
                                                {'=', "Key -"},
                                                {'$', "Key 4"},
                                                {'+', "Key ;"},
                                                {'*', "Key :"},
                                                {'?', "Key /"}}};
  for (const char character : text) {
    const auto shifted = std::ranges::find(kShifted, character, &Shifted::character);
    if (character == '\n') {
      machine.press({"Key Return"});
    } else if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", shifted->key);
    } else {
      machine.type(std::string(1, character));
    }
  }
}

std::string screen(TestMachine& machine) {
  std::string text;
  for (const std::uint8_t character : machine.memory(kScreen, kColumns * kRows)) {
    text += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// To BASIC, with the screen's mode it asks for.
void start_basic(TestMachine& machine) {
  machine.run(kStartFrames);
  type(machine, "1\n");
  machine.run(30);
}

const emu::TapeDeckStatus& deck(TestMachine& machine) {
  return *machine.session().core().service<emu::TapeDeckStatus>();
}

} // namespace

TEST_CASE("PHC-25 models boot and calculate (local)", "[phc25][local]") {
  for (const char* model : {"phc25", "phc25j"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("phc25", model);
      start_basic(machine);
      CHECK(shows(machine, "SANYO BASIC"));
      type(machine, "PRINT 6*7+1000\n");
      machine.run(10);
      CHECK(shows(machine, " 1042"));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("PHC-25 picture timing (local)", "[phc25][local]") {
  TestMachine machine("phc25", "phc25");
  // 312 lines of 912 ticks of 14.318 MHz
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.3207).epsilon(0.0001));
  CHECK(machine.session().core().video().height == 280);
  start_basic(machine);
  // BASIC's clock counts six three-hundredths of a second in each frame
  const auto count = [&] { return machine.peek(0xF900) | machine.peek(0xF901) << 8; };
  const int before = count();
  machine.run(50);
  CHECK(count() - before == 300);
}

TEST_CASE("PHC-25 text is lit letters on a dark field in a black border (local)", "[phc25][local]") {
  TestMachine machine("phc25", "phc25");
  start_basic(machine);
  const auto video = machine.session().core().video();
  std::set<std::uint32_t> colours;
  int lit = 0;
  for (int index = 0; index < video.height * video.pitch; ++index) {
    colours.insert(video.pixels[index]);
    lit += video.pixels[index] == 0xFF00C000u ? 1 : 0;
  }
  CHECK(colours == std::set<std::uint32_t>{0xFF000000u, 0xFF00C000u, 0xFF008000u});
  CHECK(lit > 1500); // four lines of text, with the cursor or without
  CHECK(lit < video.height * video.width / 6);
  CHECK(video.pixels[0] == 0xFF000000u);
}

TEST_CASE("PHC-25 graphics modes (local)", "[phc25][local]") {
  TestMachine machine("phc25", "phc25");
  start_basic(machine);
  type(machine, "10 SCREEN 4\n20 LINE (0,0)-(255,191)\n30 GOTO 30\nRUN\n");
  machine.run(60);
  const auto video = machine.session().core().video();
  std::set<std::uint32_t> colours;
  for (int y = 0; y < video.height; ++y) {
    colours.insert(video.pixels[y * video.pitch]);
  }
  // the border is lit, and black where the chip is stopped to make 50 Hz of its 60
  CHECK(colours == std::set<std::uint32_t>{0xFF000000u, 0xFF00C000u});
  for (int index = 0; index < video.height * video.pitch; ++index) {
    colours.insert(video.pixels[index]);
  }
  CHECK(colours == std::set<std::uint32_t>{0xFF000000u, 0xFF00C000u, 0xFF008000u});
  // the diagonal's two ends: the picture's corners are written
  CHECK((machine.peek(kScreen) & 0x80) != (machine.peek(kScreen + 1) & 0x80));
}

TEST_CASE("PHC-25 PLAY sounds its notes (local)", "[phc25][local]") {
  TestMachine machine("phc25", "phc25");
  start_basic(machine);
  machine.press({"Key Lock"}); // PLAY's letters have to be capitals, which are the shifted ones here
  type(machine, "PLAY \"O4L1A\"\n");
  // count the waves in half a second of sound
  int rises = 0;
  int frames = 0;
  bool high = false;
  std::size_t samples = 0;
  const auto idle = machine.session().make_input();
  machine.run(4);
  while (frames < 25) {
    machine.session().run_frame(idle);
    const auto audio = machine.session().core().audio().samples;
    for (std::size_t index = 0; index < audio.size(); index += 2) {
      const bool now = high ? audio[index] > -100 : audio[index] > 100;
      rises += now && !high ? 1 : 0;
      high = now;
    }
    samples += audio.size() / 2;
    ++frames;
  }
  CHECK(static_cast<double>(rises) * emu::kAudioSampleRate / static_cast<double>(samples) ==
        Catch::Approx(440.0).margin(6));
}

TEST_CASE("PHC-25 joysticks need the synthesiser (local)", "[phc25][local]") {
  {
    TestMachine machine("phc25", "phc25");
    CHECK(machine.session().controller().find_button("P1 Fire").has_value());
  }
  TestMachine machine("phc25", "phc25", {{"psg", false}});
  CHECK_FALSE(machine.session().controller().find_button("P1 Fire").has_value());
  start_basic(machine);
  CHECK(shows(machine, "Ready"));
}

TEST_CASE("PHC-25 tapes load, accelerated or not (local)", "[phc25][local]") {
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("phc25", "phc25", {{"accelerate", accelerate}});
    start_basic(machine);
    machine.insert_file("tape", kSoftware / "crash.phc");
    type(machine, "CLOAD\n");
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return deck(machine).playing(); }, 50));
    REQUIRE(machine.run_until([&] { return !deck(machine).playing(); }, 4000));
    const std::size_t index = accelerate ? 1 : 0;
    frames[index] = machine.session().core().counters().frame - start;
    machine.run(10);
    CHECK(shows(machine, "Found:CRASH"));
    loaded[index] = machine.memory(0xC000, 0x2000);
  }
  const bool same = loaded[0] == loaded[1];
  CHECK(same);
  CHECK(frames[1] * 2 < frames[0]);
}

TEST_CASE("PHC-25 programs run from tape (local)", "[phc25][local]") {
  for (const char* file : {"packman.phc", "laser.phc"}) {
    DYNAMIC_SECTION(file) {
      TestMachine machine("phc25", "phc25");
      start_basic(machine);
      machine.insert_file("tape", kSoftware / file);
      type(machine, "CLOAD\n");
      machine.press({"Play Tape"}, 1, 0);
      REQUIRE(machine.run_until([&] { return deck(machine).playing(); }, 50));
      REQUIRE(machine.run_until([&] { return !deck(machine).playing(); }, 4000));
      machine.run(10);
      const auto before = screen(machine);
      type(machine, "RUN\n");
      machine.run(200);
      CHECK_FALSE(shows(machine, "Error"));
      CHECK(screen(machine) != before);
      CHECK_FALSE(shows(machine, "Found:"));
    }
  }
}

TEST_CASE("PHC-25 programs saved to tape load again (local)", "[phc25][local]") {
  TestMachine machine("phc25", "phc25");
  start_basic(machine);
  type(machine, "10 PRINT 6*7+500\n");
  machine.press({"Record Tape"}, 1, 0);
  type(machine, "CSAVE\"T\"\n");
  REQUIRE(machine.run_until([&] { return deck(machine).tape_recording(); }, 100));
  REQUIRE(machine.run_until([&] { return !deck(machine).tape_recording(); }, 3000));
  machine.press({"Stop Tape"}, 1, 4);
  type(machine, "NEW\n");
  machine.press({"Rewind Tape"}, 1, 4);
  type(machine, "CLOAD\n");
  machine.press({"Play Tape"}, 1, 0);
  REQUIRE(machine.run_until([&] { return deck(machine).playing(); }, 50));
  REQUIRE(machine.run_until([&] { return !deck(machine).playing(); }, 3000));
  machine.run(10);
  type(machine, "RUN\n");
  machine.run(10);
  CHECK(shows(machine, " 542"));
}

TEST_CASE("PHC-25 printer (local)", "[phc25][local]") {
  TestMachine machine("phc25", "phc25");
  start_basic(machine);
  machine.press({"Key Lock"}); // for capitals
  type(machine, "LPRINT \"AB\"");
  auto input = machine.session().make_input();
  input.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  std::string printed;
  for (int frame = 0; frame < 30; ++frame) {
    machine.session().run_frame(input);
    for (const std::uint8_t byte : machine.session().core().service<emu::Printer>()->printed()) {
      printed += static_cast<char>(byte);
    }
  }
  CHECK(printed.starts_with("AB\r"));
}

TEST_CASE("PHC-25 states replay (local)", "[phc25][local]") {
  for (const char* model : {"phc25", "phc25j"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("phc25", model);
      cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
        if (frame == 60) {
          return {"Key 1"};
        }
        if (frame == 70) {
          return {"Key Return"};
        }
        if (frame > 100 && frame % 8 < 4) {
          return {frame % 16 < 8 ? "Key A" : "Key 5"};
        }
        return {};
      });
    }
  }
}

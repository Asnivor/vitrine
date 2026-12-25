// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The APF M-1000 and the Imagination Machine: the console's own game and cartridges start, BASIC takes a line, saves a
// program on tape and disk and gets it back, real tapes load, and states replay.

#include "cores/apf/cartridge.h"
#include "cores/apf/controls.h"
#include "cores/apf/video.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/floppy/formats/apf/apf_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
namespace apf = cores::apf;

const std::filesystem::path kLocal = cores::testing::kLocalData / "usgames";
constexpr const char* kConsole = "m1000";
constexpr const char* kComputer = "imagination";
constexpr int kStartFrames = 150;
constexpr std::uint16_t kScreen = 0x0200;

void skip_without_basic(TestMachine& machine) {
  if (machine.peek(0x6800) != 0x7E) {
    SKIP("The APF BASIC cartridge isn't here");
  }
}

// The title waits for a key of a hand controller, then BASIC starts.
void start_basic(TestMachine& machine) {
  machine.run(kStartFrames);
  machine.press({"P1 Enter"});
  machine.run(60);
}

// The text screen's 16 rows of 32 characters.
std::string screen(TestMachine& machine) {
  constexpr int kColumns = 32;
  std::string text;
  for (int at = 0; at < 0x200; ++at) {
    const int code = machine.peek(static_cast<std::uint16_t>(kScreen + at)) & 0x3F;
    text += static_cast<char>(code < 0x20 ? code + 0x40 : code);
    if (at % kColumns == kColumns - 1) {
      text += '\n';
    }
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view words) { return screen(machine).find(words) != std::string::npos; }

// Types on the teletype's keys, its shifted characters too.
void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"}, 4, 12);
    } else if (character == '"') {
      machine.press_shifted("Key Shift", "Key 2");
    } else if (character == '=') {
      machine.press_shifted("Key Shift", "Key -");
    } else if (character == '+') {
      machine.press_shifted("Key Shift", "Key ;");
    } else {
      machine.type(std::string_view(&character, 1));
    }
  }
}

} // namespace

TEST_CASE("APF cartridges", "[apf]") {
  apf::Cartridge cartridge;
  CHECK_THROWS_AS(apf::Cartridge::check(std::vector<std::uint8_t>(0x2800)), std::runtime_error);
  CHECK_THROWS_AS(apf::Cartridge::check({}), std::runtime_error);

  SECTION("a game") {
    cartridge.insert(std::vector<std::uint8_t>(0x1000, 0xBB));
    CHECK(cartridge.read(0x8000) == 0xBB);
    CHECK(cartridge.read(0x9000) == 0xFF);
    CHECK(cartridge.read(0x6800) == 0xFF);
    cartridge.write(0x9800, 1);
    CHECK(cartridge.read(0x9800) == 0xFF);
  }
  SECTION("Space Destroyers has RAM") {
    cartridge.insert(std::vector<std::uint8_t>(0x1800, 0xBB));
    cartridge.write(0x9BFF, 0x12);
    CHECK(cartridge.read(0x9BFF) == 0x12);
    CHECK(cartridge.read(0x97FF) == 0xBB);
    CHECK(cartridge.read(0x9C00) == 0xFF);
  }
  SECTION("BASIC's parts in either order") {
    std::vector<std::uint8_t> low(0x1000, 0x7E);
    std::vector<std::uint8_t> high(0x2000, 0xBB);
    auto low_first = low;
    low_first.insert(low_first.end(), high.begin(), high.end());
    auto high_first = high;
    high_first.insert(high_first.end(), low.begin(), low.end());
    for (const auto& image : {low_first, high_first}) {
      apf::Cartridge::check(image);
      cartridge.insert(image);
      CHECK(cartridge.read(0x6800) == 0x7E);
      CHECK(cartridge.read(0x7800) == 0xFF);
      CHECK(cartridge.read(0x8000) == 0xBB);
      CHECK(cartridge.read(0x9FFF) == 0xBB);
    }
  }
}

TEST_CASE("APF picture: a change to graphics part of the way down", "[apf]") {
  // Cell 0 is character 1, whose 16 lines are lit in turn; every other cell is character 0, blank.
  std::array<std::uint8_t, 0x400> ram{};
  ram.fill(0);
  ram[0] = 1;
  ram[0x210] = 0xFF; // its first line
  constexpr int kLine = devices::vdg::kLineDuration;
  constexpr int kPictureTop = devices::vdg::kActiveAreaStart;
  const auto lit = [](const apf::Video& video, int line) {
    // in the first cell, against the last's
    const std::uint32_t* row = video.pixels() + static_cast<std::ptrdiff_t>(line - 14) * apf::Video::kWidth;
    return row[116] != row[116 + 496];
  };

  apf::Video video{std::span<const std::uint8_t>(ram)};
  video.power_on(0);
  video.set_latch_open(true, 0);
  SECTION("from the top the picture is straight") {
    video.set_mode(true, true, 0);
    video.run_to(apf::Video::kFrameTicks);
    CHECK(lit(video, kPictureTop));
    CHECK_FALSE(lit(video, kPictureTop + 1));
  }
  SECTION("nine lines of text, less than a row, don't move the address") {
    video.set_mode(false, true, 0);
    video.set_mode(true, true, static_cast<std::int64_t>(kPictureTop + 9) * kLine);
    video.run_to(apf::Video::kFrameTicks);
    CHECK(lit(video, kPictureTop + 9));
    CHECK_FALSE(lit(video, kPictureTop + 10));
  }
}

TEST_CASE("APF hand controllers", "[apf]") {
  emu::ControllerDefinition definition("test");
  apf::Controls controls(definition, false);
  emu::InputFrame input(definition);
  input.set_pressed(*definition.find_button("P1 Enter"), true);
  input.set_pressed(*definition.find_button("P2 Up"), true);
  controls.sample(input);
  CHECK(controls.pads(0b0111) == 0xFD);
  CHECK(controls.pads(0b1101) == 0xBF);
  CHECK(controls.pads(0b0101) == 0xBD);
  CHECK(controls.pads(0b1111) == 0xFF);
  CHECK(controls.keyboard(0) == 0xFF);
}

TEST_CASE("APF M-1000 starts Rocket Patrol (local)", "[apf]") {
  TestMachine machine("apf", kConsole);
  machine.run(kStartFrames);
  CHECK(machine.lit_pixels() > 1000);
  cores::testing::check_controls(machine);
}

TEST_CASE("APF M-1000 replays (local)", "[apf]") {
  TestMachine machine("apf", kConsole);
  machine.run(kStartFrames);
  cores::testing::check_replay(machine, 240, [](int frame) {
    return frame % 40 < 20 ? std::vector<std::string>{"P1 Enter", "P1 Right"} : std::vector<std::string>{"P2 1"};
  });
}

TEST_CASE("APF BASIC answers a line (local)", "[apf]") {
  TestMachine machine("apf", kComputer);
  skip_without_basic(machine);
  start_basic(machine);
  cores::testing::check_controls(machine);
  type(machine, "PRINT 12+34\n");
  machine.run(30);
  INFO(screen(machine));
  CHECK(shows(machine, "46"));
}

TEST_CASE("APF BASIC keeps a program on a disk (local)", "[apf]") {
  TestMachine machine("apf", kComputer);
  skip_without_basic(machine);
  machine.insert("disk1", std::vector<std::uint8_t>(devices::kApfDiskTracks * devices::kApfTrackSize, 0xE5), "new.dsk");
  start_basic(machine);
  type(machine, "INIT\n");
  machine.run(60 * 60);
  INFO(screen(machine));
  type(machine, "10 PRINT 17+25\nSAVE \"TEST\"\n");
  machine.run(60 * 20);
  type(machine, "10 PRINT 3\n");
  type(machine, "RUN \"TEST\"\n"); // which only fetches it
  machine.run(60 * 20);
  type(machine, "RUN\n");
  machine.run(60);
  CHECK(shows(machine, "42"));
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk1"), 0);
  REQUIRE(written.has_value());
  CHECK(written->image.size() == devices::kApfDiskTracks * devices::kApfTrackSize);
}

TEST_CASE("APF Imagination Machine loads a tape (local)", "[apf]") {
  TestMachine machine("apf", kComputer);
  skip_without_basic(machine);
  machine.insert_file("tape", kLocal / "apfimag_cass/zap/r_eisman_zap.wav");
  start_basic(machine);
  type(machine, "CLOAD\n");
  machine.run(120);
  INFO(screen(machine));
  CHECK(shows(machine, "REWIND TAPE"));
  type(machine, "\n");
  machine.press({"Play Tape"});
  machine.run(60 * 80);
  CHECK_FALSE(shows(machine, "ERROR"));
  type(machine, "LIST\n");
  machine.run(700); // to the end of it
  CHECK(shows(machine, "POKE"));
}

TEST_CASE("APF cartridges start (local)", "[apf]") {
  for (const char* const name : {"blckjack/blackjck.bin", "baseball/baseball.bin", "pinball/pinball.bin"}) {
    INFO(name);
    TestMachine machine("apf", kConsole);
    machine.insert_file("cartridge", kLocal / "apfm1000" / name);
    machine.run(300);
    CHECK(machine.lit_pixels() > 1000);
  }
}

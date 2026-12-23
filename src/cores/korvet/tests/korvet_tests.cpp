// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Korvet: every ROM boots and answers its keyboard, the picture's memory writes and finds colours, CP/M and its
// games run from disk, tapes load in real time and accelerated, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "korvet";

constexpr int kLeftBorder = 12;
constexpr int kTopBorder = 16;

// Puts a program at &8000, which is RAM in every map, and starts it in place of the ROM.
void run_code(TestMachine& machine, const std::vector<std::uint8_t>& code) {
  auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(ram != nullptr);
  for (std::size_t index = 0; index < code.size(); ++index) {
    ram->poke(0x8000 + index, code[index]);
  }
  REQUIRE(machine.session().core().service<emu::Debuggable>()->set_register("PC", 0x8000));
  machine.run(2);
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

// Types lines of BASIC: the machine's Shift gives these signs with other keys than most.
void type_basic(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "+!\"#%&'()=*>";
  constexpr std::string_view kPlain = ";12356789-:.";
  for (const char c : text) {
    const std::size_t at = kShifted.find(c);
    if (at == std::string_view::npos) {
      machine.type(std::string_view(&c, 1));
    } else {
      machine.press_shifted("Key Left Shift", "Key " + std::string(1, kPlain[at]));
    }
  }
}

} // namespace

TEST_CASE("Korvet ROMs boot and their keyboards type (local)", "[korvet][local]") {
  for (const char* rom : {"2.0", "1.1", "cpm", "neiva", "bk8t", "kontur1", "kontur2"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("korvet", "pk8020", {{"rom", std::string(rom)}});
      machine.run(600);
      CHECK(machine.lit_pixels() > 100);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Korvet picture timing (local)", "[korvet][local]") {
  TestMachine machine("korvet", "pk8020");
  // 312 lines of 656 dots at 10 MHz
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(1e7 / (312 * 656)));
  const auto video = machine.session().core().video();
  CHECK(video.width == 536);
  CHECK(video.height == 288);
}

TEST_CASE("Korvet picture memory writes and finds a colour in one access (local)", "[korvet][local]") {
  TestMachine machine("korvet", "pk8020");
  run_code(machine, {
                        0x3E, 0x6C, 0x32, 0x7F, 0x3A, // map 27: the registers at &BF00, the picture at &C000
                        0x3E, 0x8A, 0x32, 0xBF, 0xBF, // by colour, writing colour 5
                        0x3E, 0xF0, 0x32, 0x00, 0xC0, // the left four dots
                        0x3E, 0x03, 0x32, 0xBF, 0xBF, // by plane: ink in planes 1 and 2
                        0x3E, 0x03, 0x32, 0x00, 0xC0, // the right two dots
                        0x3E, 0xD0, 0x32, 0xBF, 0xBF, // where is colour 5?
                        0x3A, 0x00, 0xC0, 0x32, 0x00, 0x90, 0x3E, 0x20, 0x32, 0xBF, 0xBF, // plane 1 alone
                        0x3A, 0x00, 0xC0, 0x32, 0x01, 0x90, 0x3E, 0xC5, 0x32, 0xFB, 0xBF, // colour 5 is bright red
                        0x3E, 0x26, 0x32, 0xFB, 0xBF,                                     // colour 6 is green
                        0x76,
                    });
  CHECK(machine.peek(0x0000, "Video RAM") == 0xF0);
  CHECK(machine.peek(0x4000, "Video RAM") == 0x03);
  auto* picture = machine.session().core().service<emu::MemoryDomains>()->find("Video RAM");
  CHECK(picture->peek(0x8000) == 0xF3);
  CHECK(machine.peek(0x9000, "RAM") == 0x0F); // 0 where the colour is
  CHECK(machine.peek(0x9001, "RAM") == 0x03);
  const auto video = machine.session().core().video();
  const auto* line = video.pixels + static_cast<std::ptrdiff_t>(kTopBorder) * video.pitch + kLeftBorder;
  CHECK(line[0] == 0xFFFF5555);
  CHECK(line[3] == 0xFFFF5555);
  CHECK(line[4] == 0xFF000000);
  CHECK(line[6] == 0xFF00AA00);
}

TEST_CASE("Korvet games start from CP/M (local)", "[korvet][local]") {
  TestMachine machine("korvet", "pk8020");
  machine.insert_file("disk1", kSoftware / "games/disk3.kdi");
  machine.run(900);
  CHECK(colours_of(machine).size() == 2); // the prompt
  machine.type("FILLER\n");
  machine.run(900);
  CHECK(colours_of(machine).size() >= 4);
}

TEST_CASE("Korvet tapes load back what was saved (local)", "[korvet][local]") {
  const std::vector<std::uint8_t> blank{'R', 'I', 'F',  'F',  0x2C, 0,   0,   0,   'W', 'A', 'V', 'E',  'f',
                                        'm', 't', ' ',  16,   0,    0,   0,   1,   0,   1,   0,   0x44, 0xAC,
                                        0,   0,   0x44, 0xAC, 0,    0,   1,   0,   8,   0,   'd', 'a',  't',
                                        'a', 8,   0,    0,    0,    128, 128, 128, 128, 128, 128, 128,  128};
  TestMachine recorder("korvet", "pk8010");
  recorder.insert("tape", blank, "blank.wav");
  recorder.run(500);
  type_basic(recorder, "\n10 FOR I=0 TO 9\n20 NEXT\n30 POKE 45000,90\n");
  recorder.press({"Record Tape"});
  type_basic(recorder, "SAVE \"CAS:A\"\n");
  recorder.run(900);
  recorder.press({"Stop Tape"});
  const auto tape = recorder.session().core().service<emu::MediaBay>()->written(recorder.slot("tape"), 0);
  REQUIRE(tape.has_value());

  std::vector<int> frames;
  for (const bool accelerate : {false, true}) {
    TestMachine player("korvet", "pk8010", {{"accelerate", accelerate}});
    player.run(500);
    player.insert("tape", tape->image, "saved.csw");
    type_basic(player, "\nRUN \"CAS:\"\n");
    player.press({"Play Tape"});
    int count = 0;
    while (count < 1500 && player.peek(45000, "RAM") != 90) { // the program that was saved writes it
      player.run(1);
      ++count;
    }
    CHECK(player.peek(45000, "RAM") == 90);
    frames.push_back(count);
  }
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("Korvet disks keep what CP/M writes (local)", "[korvet][local]") {
  TestMachine machine("korvet", "pk8020");
  machine.insert_file("disk1", kSoftware / "games/disk3.kdi");
  machine.run(900);
  machine.type("SAVE 1 QQ.COM\n");
  machine.run(400);
  const auto disk = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk1"), 0);
  REQUIRE(disk.has_value());
  const std::string name = "QQ      COM";
  CHECK(std::ranges::search(disk->image, name).begin() != disk->image.end());
}

TEST_CASE("Korvet joystick and speaker (local)", "[korvet][local]") {
  TestMachine machine("korvet", "pk8020");
  run_code(machine, {
                        0xF3,                               // no interrupts
                        0x3E, 0x5C, 0x32, 0x7F, 0x3A,       // map 23: the devices at &FE00
                        0x3E, 0x9B, 0x32, 0x0B, 0xFE,       // the joystick's 8255, all inputs
                        0x3E, 0x36, 0x32, 0x03, 0xFE,       // timer channel 0: a square wave
                        0xAF, 0x32, 0x00, 0xFE,             // of 2 MHz / 2048
                        0x3E, 0x08, 0x32, 0x00, 0xFE,       //
                        0x3E, 0x80, 0x32, 0x33, 0xFE,       // the printer's 8255, all outputs
                        0x3E, 0x08, 0x32, 0x32, 0xFE,       // which lets the timer through to the speaker
                        0x3A, 0x09, 0xFE, 0x32, 0x00, 0x90, // the joystick's port, again and again
                        0xC3, 0x23, 0x80,
                    });
  const auto idle = machine.peek(0x9000, "RAM");
  machine.press({"P1 Up"}, 4, 0);
  const auto up = machine.peek(0x9000, "RAM");
  CHECK(up != idle);
  machine.press({"P1 Button 1"}, 4, 0);
  CHECK(machine.peek(0x9000, "RAM") != up);
  machine.run(2);
  CHECK(machine.peek(0x9000, "RAM") == idle);
  const auto samples = machine.session().core().audio().samples;
  int changes = 0;
  for (std::size_t index = 2; index < samples.size(); index += 2) {
    changes += (samples[index] > 0) != (samples[index - 2] > 0) ? 1 : 0;
  }
  // 976 Hz for a frame of 1/48.86 s crosses zero 40 times
  CHECK(changes >= 36);
  CHECK(changes <= 44);
}

TEST_CASE("Korvet states replay the same (local)", "[korvet][local]") {
  for (const char* model : {"pk8020", "pk8010"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("korvet", model);
      cores::testing::check_replay(machine, 700, [](int frame) -> std::vector<std::string> {
        return frame > 500 && frame % 10 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
      });
    }
  }
}

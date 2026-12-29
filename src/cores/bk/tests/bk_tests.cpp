// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Elektronika BK: its ROMs boot and answer the keyboard, tapes load in real time and accelerated and read back,
// programs start, and states replay.

#include "cores/bk/smk512.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kStartFrames = 200; // the ROMs' greeting and prompt

// Types on the machine's keys, with the shifted characters the tests need.
void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    switch (character) {
    case '"':
      machine.press_shifted("Key Shift", "Key 2", 5, 5);
      break;
    case '=':
      machine.press_shifted("Key Shift", "Key -", 5, 5);
      break;
    default:
      machine.type(std::string(1, character), 5, 5);
      break;
    }
  }
}

int word_at(TestMachine& machine, std::uint16_t address) {
  return machine.peek(address) | (machine.peek(static_cast<std::uint16_t>(address + 1)) << 8);
}

std::vector<std::uint8_t> bin_file(std::uint16_t address, const std::vector<std::uint16_t>& words) {
  std::vector<std::uint8_t> file;
  const auto add = [&file](std::uint16_t word) {
    file.push_back(static_cast<std::uint8_t>(word & 0xFF));
    file.push_back(static_cast<std::uint8_t>(word >> 8));
  };
  add(address);
  add(static_cast<std::uint16_t>(words.size() * 2));
  for (const std::uint16_t word : words) {
    add(word);
  }
  return file;
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

} // namespace

TEST_CASE("Elektronika BK picture timing (local)", "[bk][local]") {
  for (const char* model : {"bk-0010", "bk-0010-01", "bk-0011m"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(48.828125));
      const auto video = machine.session().core().video();
      CHECK(video.width == 624);
      CHECK(video.height == 288);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Elektronika BK models boot (local)", "[bk][local]") {
  for (const char* model : {"bk-0010", "bk-0010-01", "bk-0011m"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      // a BK-0011M looks for a disk for nine seconds before it starts BASIC
      machine.run(std::string_view(model) == "bk-0011m" ? 1200 : kStartFrames);
      const int greeting = machine.lit_pixels();
      CHECK(greeting > 500);
      type(machine, "ABC");
      CHECK(machine.lit_pixels() != greeting);
    }
  }
}

TEST_CASE("BK-0010-01 BASIC calculates (local)", "[bk][local]") {
  TestMachine machine("bk", "bk-0010-01");
  machine.run(kStartFrames);
  type(machine, "POKE 12288,1234\n");
  machine.run(30);
  CHECK(word_at(machine, 12288) == 1234);
}

TEST_CASE("BK programs go straight into memory (local)", "[bk][local]") {
  // MOV #123456, @#2000 ; BR .
  const std::vector<std::uint16_t> program = {0012737, 0123456, 0002000, 0000777};
  for (const char* model : {"bk-0010", "bk-0010-01"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      machine.insert("program", bin_file(01000, program), "test.bin");
      machine.run(kStartFrames);
      CHECK(word_at(machine, 02000) == 0123456);
      CHECK(word_at(machine, 0264) == 01000);
      CHECK(word_at(machine, 0350) == 8); // what a packed program looks at
    }
  }
  SECTION("over the stack") {
    TestMachine machine("bk", "bk-0010-01");
    std::vector<std::uint16_t> words(8, 01000); // from 760 to 777, where the loader's return address is
    words.insert(words.end(), program.begin(), program.end());
    machine.insert("program", bin_file(0760, words), "test.bin");
    machine.run(kStartFrames);
    CHECK(word_at(machine, 02000) == 0123456);
  }
}

TEST_CASE("BK user port: a joystick, an AY and a Covox (local)", "[bk][local]") {
  constexpr std::uint16_t kPort = 0177714;
  constexpr std::uint16_t kSeen = 02000;
  // how often a second of sound rises through its middle
  const auto rises = [](TestMachine& machine) {
    int count = 0;
    int before = 0;
    for (int frame = 0; frame < 49; ++frame) {
      machine.run(1);
      const auto samples = machine.session().core().audio().samples;
      for (std::size_t at = 0; at < samples.size(); at += 2) {
        count += before < 0 && samples[at] >= 0 ? 1 : 0;
        before = samples[at];
      }
    }
    return count;
  };
  SECTION("the joystick's lines, and a tone on the AY") {
    std::vector<std::uint16_t> program = {0005037, kSeen}; // CLR @#2000
    for (const auto& [number, value] : std::vector<std::pair<int, int>>{{0, 100}, {1, 0}, {7, 0x3E}, {8, 15}}) {
      // MOV and MOVB to the port: the register's number and its value, both inverted
      const std::vector<std::uint16_t> write = {0012737, static_cast<std::uint16_t>(~number),       kPort,
                                                0112737, static_cast<std::uint16_t>(~value & 0xFF), kPort};
      program.insert(program.end(), write.begin(), write.end());
    }
    program.insert(program.end(), {0053737, kPort, kSeen, 0000774}); // BIS @#177714,@#2000 and again
    TestMachine machine("bk", "bk-0010-01", {{"sound", std::string("ay")}});
    machine.insert("program", bin_file(01000, program), "test.bin");
    machine.run(kStartFrames);
    CHECK(word_at(machine, kSeen) == 0);
    int expected = 0;
    int line = 1;
    for (const char* name :
         {"P1 Up", "P1 Right", "P1 Down", "P1 Left", "P1 Fire", "P1 Fire 2", "P1 Fire 3", "P1 Fire 4", "P2 Up",
          "P2 Right", "P2 Down", "P2 Left", "P2 Fire", "P2 Fire 2", "P2 Fire 3", "P2 Fire 4"}) {
      machine.press({name}, 2, 2);
      expected |= line;
      line *= 2;
      CHECK(word_at(machine, kSeen) == expected);
    }
    // 12 MHz / 7 / 16 / 100 is 1071 Hz
    const int rate = rises(machine);
    CHECK(rate > 1050);
    CHECK(rate < 1100);
  }
  SECTION("the Covox") {
    TestMachine machine("bk", "bk-0010-01", {{"sound", std::string("covox")}});
    // INC R0; MOV R0,@#177714; and again: a sawtooth
    machine.insert("program", bin_file(01000, {0005200, 0010037, kPort, 0000774}), "test.bin");
    machine.run(kStartFrames);
    CHECK(rises(machine) > 100);
  }
  SECTION("the stereo Covox has the port's upper byte on the right") {
    TestMachine machine("bk", "bk-0010-01", {{"sound", std::string("covox-stereo")}});
    // ADD #400,R0; MOV R0,@#177714; and again: a sawtooth in the upper byte alone
    machine.insert("program", bin_file(01000, {0062700, 0400, 0010037, kPort, 0000773}), "test.bin");
    machine.run(kStartFrames);
    const auto samples = machine.session().core().audio().samples;
    int left = 0;
    int right = 0;
    for (std::size_t at = 2; at + 1 < samples.size(); at += 2) {
      left += std::abs(samples[at] - samples[at - 2]);
      right += std::abs(samples[at + 1] - samples[at - 1]);
    }
    CHECK(left * 20 < right);
  }
}

TEST_CASE("BK tapes load, accelerated or not (local)", "[bk][local]") {
  constexpr std::uint16_t kLoad = 12288;
  std::vector<std::uint16_t> words;
  for (int index = 0; index < 300; ++index) {
    words.push_back(static_cast<std::uint16_t>(index * 9973));
  }
  const auto file = bin_file(kLoad, words);
  const std::vector<std::uint8_t> expected(file.begin() + 4, file.end());
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("bk", "bk-0010-01", {{"accelerate", accelerate}});
    machine.run(kStartFrames);
    machine.insert("tape", file, "T.bin");
    // BASIC's own BLOAD looks for "T     .BIN": other programs' tapes are loaded in the monitor.
    type(machine, "MO\n");
    machine.run(60);
    type(machine, "M\nT");
    machine.press({"Play Tape"}, 1, 0);
    machine.press({"Key Enter"}, 5, 5);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
    frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
    machine.run(60);
    const auto loaded = machine.memory(kLoad, expected.size());
    const auto different = std::ranges::mismatch(loaded, expected).in1 - loaded.begin();
    INFO("the first difference is at " << different);
    CHECK((loaded == expected));
  }
  CHECK(frames[1] * 2 < frames[0]);
}

TEST_CASE("BK programs load from recordings of real tapes (local)", "[bk][local]") {
  for (const char* model : {"bk-0010", "bk-0010-01"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      machine.run(kStartFrames);
      machine.insert_file("tape", cores::testing::kLocalData / "bk0010/mame-sl/wav/digger.wav");
      if (std::string_view(model) == "bk-0010") {
        type(machine, "P M\n");
      } else {
        type(machine, "MO\n");
      }
      machine.run(60);
      type(machine, "M\nD"); // the name on the tape is "Digger", and must be typed so
      machine.press({"Key Small"}, 5, 5);
      type(machine, "IGGER");
      machine.press({"Play Tape"}, 1, 0);
      machine.press({"Key Enter"}, 5, 5);
      REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 4000));
      machine.run(300);
      // It starts itself. Its title: a frame and large letters, 13648 pixels; the greeting has about 2000.
      CHECK(machine.lit_pixels() > 10000);
      CHECK(machine.lit_pixels() < 20000);
    }
  }
}

TEST_CASE("BK disks start their systems (local)", "[bk][local]") {
  const auto systems =
      cores::testing::kLocalData / "bk0010/tosec/Elektronika BK-0010-0011M - Operating Systems (TOSEC-v2014-01-23)";
  SECTION("ANDOS on a BK-0010-01 with the controller") {
    TestMachine machine("bk", "bk-0010-01", {{"disk", true}});
    machine.insert_file("disk1", systems / "Andos v3.30 (19xx)(-)" / "Andos v3.30 (19xx)(-).img");
    machine.run(kStartFrames);
    type(machine, "S160000\n");
    machine.run(400);
    CHECK(machine.lit_pixels() > 15000); // its picture of 19860; the greeting has about 2000
  }
  SECTION("MKDOS's own format") {
    TestMachine machine("bk", "bk-0010-01", {{"disk", true}});
    machine.insert_file("disk1",
                        systems / "MKDos v3.15 (1995)(Michael Korolev)" / "MKDos v3.15 (1995)(Michael Korolev).bkd");
    machine.run(kStartFrames);
    type(machine, "S160000\n");
    machine.run(400);
    CHECK(machine.lit_pixels() > 5000);
  }
}

TEST_CASE("BK-0011M starts from a disk (local)", "[bk][local]") {
  TestMachine machine("bk", "bk-0011m");
  machine.insert_file("disk1", cores::testing::kLocalData /
                                   "bk0010/tosec/Elektronika BK-0010-0011M - Demos - [IMG] (TOSEC-v2024-01-15)" /
                                   "Insult Gigademo (19xx)(-)" / "Insult Gigademo (19xx)(-).img");
  machine.run(800);
  // a picture over the whole screen
  CHECK(machine.lit_pixels() > 60000);
}

TEST_CASE("BK-0011M palettes and black and white (local)", "[bk][local]") {
  TestMachine machine("bk", "bk-0011m");
  machine.run(kStartFrames);
  CHECK(colours_of(machine).size() <= 4);
  auto settings = emu::SettingsValues(machine.session().factory().settings_schema());
  settings.set("monitor", std::string("mono"));
  machine.session().put_settings(settings);
  machine.run(1);
  CHECK(colours_of(machine) == std::set<std::uint32_t>{0xFF000000u, 0xFFFFFFFFu});
}

TEST_CASE("SMK-512: the layouts of its memory", "[bk]") {
  using cores::bk::Smk512;
  Smk512 board(true);
  CHECK(board.segment(0) == Smk512::kNothing);
  CHECK(board.segment(2) == 6);
  CHECK(board.segment(7) == Smk512::kRom);
  CHECK_FALSE(board.reads_registers(0177716)); // the start address is in the ROM
  CHECK_FALSE(board.write_control(0140));      // nothing without the pattern before it
  CHECK_FALSE(board.write_control(0146));
  CHECK(board.write_control(0140));
  CHECK(board.segment(0) == Smk512::kMachine);
  CHECK(board.segment(6) == Smk512::kRom);
  CHECK(board.segment(7) == 7);
  CHECK(board.reads_registers(0177716));
  CHECK_FALSE(board.reads_registers(0176776));
  // the page's bits are 10, 2, 3 and 0
  for (const auto& [bits, page] : {std::pair{02000, 1}, {4, 2}, {010, 4}, {1, 8}, {02015, 15}}) {
    board.write_control(6);
    CHECK(board.write_control(static_cast<std::uint16_t>(0120 | bits)));
    CHECK(board.segment(3) == page * 8 + 3);
  }
  board.write_control(6);
  board.write_control(0100);
  CHECK(board.write_protected(0));
  CHECK_FALSE(board.write_protected(1));
  CHECK(board.shadows_registers());
}

TEST_CASE("SMK-512: a game that needs its memory (local)", "[bk][local]") {
  const auto disk = cores::testing::kLocalData / "bk0010/catalogue/unpacked/BKPORTAL_V0.2/BKPORTAL_V0.2.IMG";
  if (!std::filesystem::exists(disk)) {
    SKIP("no BK-Portal here");
  }
  TestMachine machine("bk", "bk-0011m", {{"controller", std::string("smk512")}});
  machine.insert_file("disk1", disk);
  machine.run(1000);
  machine.press({"Key Enter"}, 6, 250);
  machine.press({"Key Down"}, 6, 30);
  machine.press({"Key Enter"}, 6);
  // the title, whose name is in big green letters
  CHECK(machine.run_until([&] { return machine.lit_pixels() > 15'000; }, 2000));
}

TEST_CASE("BK states round-trip and replay (local)", "[bk][local]") {
  for (const char* model : {"bk-0010", "bk-0010-01", "bk-0011m"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      cores::testing::check_replay(machine, 500, [](int frame) -> std::vector<std::string> {
        const bool down = frame > 150 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}

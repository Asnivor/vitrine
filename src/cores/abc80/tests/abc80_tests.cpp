// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ABC 80: it boots with every ROM and option, takes what is typed, keeps the frame's time and the picture's place,
// loads tapes in real time and accelerated, writes one that loads again, runs programs from disks and replays.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "abc";
constexpr int kStartFrames = 150;
constexpr int kRows = 24;
constexpr int kColumns = 40;

std::string control_of(char character) {
  switch (character) {
  case ' ':
    return "Key Space";
  case '\n':
    return "Key Return";
  default:
    return "Key " + std::string(1, character);
  }
}

void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!\"#%&/()=?>*;:_";
  constexpr std::string_view kKeys = "123567890+<',.-";
  for (const char character : text) {
    const auto place = kShifted.find(character);
    if (place != std::string_view::npos) {
      machine.press_shifted("Key Shift", control_of(kKeys[place]));
    } else {
      machine.press({control_of(character)});
    }
  }
}

// The picture's memory in the order of the screen.
std::string screen(TestMachine& machine) {
  std::string out;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const int block = (column / 8 + ((row >> 1) & 0x0C) + (row >> 3)) & 0x0F;
      const int offset = ((row & 7) << 7) | (block << 3) | (column & 7);
      const int character = machine.peek(static_cast<std::uint16_t>(0x7C00 + offset)) & 0x7F;
      out += character >= 0x20 ? static_cast<char>(character) : ' ';
    }
    out += '\n';
  }
  return out;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

void check_sum(TestMachine& machine) {
  type(machine, "PRINT 6*7\n");
  machine.run(20);
  INFO(screen(machine));
  CHECK(shows(machine, "42"));
}

} // namespace

TEST_CASE("ABC 80 keeps a 49.8 Hz frame of 313 lines and says what it is made of", "[abc80]") {
  const auto* factory = cores::find_core("abc80");
  REQUIRE(factory != nullptr);
  CHECK(factory->info().year == 1978);
  CHECK(factory->presets().size() == 5);
  TestMachine machine("abc80", "abc80");
  const Rational rate = machine.session().core().refresh_rate();
  CHECK(static_cast<double>(rate.num) / static_cast<double>(rate.den) == Catch::Approx(49.84).epsilon(0.001));
  const auto video = machine.session().core().video();
  CHECK(video.width == 354);
  CHECK(video.height == 298);
  cores::testing::check_controls(machine);
}

TEST_CASE("ABC 80 boots each BASIC and works a sum out (local)", "[abc80]") {
  for (const char* rom : {"9913", "10042", "11273"}) {
    DYNAMIC_SECTION("version " << rom) {
      TestMachine machine("abc80", "abc80", {{"rom", std::string(rom)}});
      machine.run(kStartFrames);
      INFO(screen(machine));
      CHECK(shows(machine, "ABC80"));
      check_sum(machine);
      CHECK(machine.lit_pixels() > 100);
    }
  }
}

TEST_CASE("ABC 80 with 16K, extended BASIC, DOS or the 80-column card boots too (local)", "[abc80]") {
  using Sync = TestMachine::Sync;
  const Sync choices[] = {{{"ram", std::string("16")}},
                          {{"extended_basic", true}},
                          {{"disk", std::string("abc830")}},
                          {{"disk", std::string("abc832")}},
                          {{"disk", std::string("abc830")}, {"dos", std::string("dosdd80")}},
                          {{"disk", std::string("abc830")}, {"dos", std::string("abcdos")}}};
  for (const Sync& sync : choices) {
    DYNAMIC_SECTION(sync.begin()->first << " " << sync.size()) {
      TestMachine machine("abc80", "abc80", sync);
      machine.run(kStartFrames);
      check_sum(machine);
    }
  }
  SECTION("TKN80") {
    TestMachine machine("abc80", "abc80", {{"tkn80", true}});
    machine.run(kStartFrames);
    CHECK(machine.session().core().video().width == 708);
    const int before = machine.lit_pixels();
    type(machine, "PRINT 6*7\n");
    machine.run(20);
    CHECK(machine.lit_pixels() > before);
  }
}

TEST_CASE("ABC 80 repeats a held key and types what shift, control and the lock make of it (local)", "[abc80]") {
  TestMachine machine("abc80", "abc80");
  machine.run(kStartFrames);
  machine.press({"Key A"}, 60, 4);
  INFO(screen(machine));
  CHECK(shows(machine, "AAAA"));
  machine.press({"Key Ctrl", "Key C"});
  auto* keyboard = machine.session().core().service<emu::OnScreenKeyboard>();
  CHECK(keyboard->lit_keys().size() == 1);
  machine.press({"Key Upper Case"});
  CHECK(keyboard->lit_keys().empty());
  type(machine, "BX");
  CHECK(shows(machine, "bx"));
}

TEST_CASE("ABC 80 saves a program on tape and loads it again (local)", "[abc80][tape]") {
  TestMachine writer("abc80", "abc80");
  writer.run(kStartFrames);
  auto* deck = writer.session().core().service<emu::TapeDeckStatus>();
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  writer.insert("tape", blank->image, "blank.csw");
  type(writer, "10 PRINT 1234+1\n20 REM SOMETHING LONGER TO SAVE\n");
  writer.press({"Record Tape"});
  type(writer, "SAVE CAS:PROV\n");
  REQUIRE(writer.run_until([&] { return deck->tape_recording(); }, 200));
  REQUIRE(writer.run_until([&] { return !deck->tape_recording(); }, 3000));
  const auto written = writer.session().core().service<emu::MediaBay>()->written(writer.slot("tape"), 0);
  REQUIRE(written.has_value());

  for (const bool fast : {true, false}) {
    DYNAMIC_SECTION((fast ? "accelerated" : "in real time")) {
      TestMachine machine("abc80", "abc80", {{"accelerate_loaders", fast}});
      machine.run(kStartFrames);
      machine.insert("tape", written->image, "prov.csw");
      machine.press({"Play Tape"});
      type(machine, "LOAD CAS:PROV\n");
      REQUIRE(machine.run_until([&] { return tape_playing(machine); }, 200));
      REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
      machine.run(20);
      type(machine, "RUN\n");
      machine.run(20);
      INFO(screen(machine));
      CHECK(shows(machine, "1235"));
    }
  }
}

TEST_CASE("ABC 80 loads a program from a recording, the same accelerated as not (local)", "[abc80][tape]") {
  std::vector<std::uint8_t> memory[2];
  int frames[2] = {0, 0};
  for (int fast = 0; fast < 2; ++fast) {
    TestMachine machine("abc80", "abc80", {{"accelerate_loaders", fast == 1}});
    machine.run(kStartFrames);
    machine.insert_file("tape", kSoftware / "abc80_cass/abcdemo/genesisproject_abcdemo.wav");
    machine.press({"Play Tape"});
    CHECK_FALSE(tape_playing(machine)); // the machine's relay holds it
    type(machine, "LOAD CAS:TESTTT\n"); // the name on the tape
    REQUIRE(machine.run_until([&] { return tape_playing(machine); }, 200));
    const auto first = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 20'000));
    frames[fast] = static_cast<int>(machine.session().core().counters().frame - first);
    machine.run(20);
    INFO(screen(machine));
    CHECK_FALSE(shows(machine, "FEL"));
    const auto start = static_cast<std::uint16_t>(machine.peek(0xFE1C) | (machine.peek(0xFE1D) << 8));
    const auto end = static_cast<std::uint16_t>(machine.peek(0xFE1E) | (machine.peek(0xFE1F) << 8));
    REQUIRE(end > start + 100);
    memory[fast] = machine.memory(start, static_cast<std::size_t>(end - start));
  }
  CHECK(memory[0] == memory[1]);
  INFO("real time " << frames[0] << " frames, accelerated " << frames[1]);
  CHECK(frames[1] * 3 < frames[0]);
}

TEST_CASE("ABC 80 lists and runs a disk's programs and writes to it (local)", "[abc80][disk]") {
  TestMachine machine("abc80", "abc80", {{"disk", std::string("abc830")}});
  machine.run(kStartFrames);
  machine.insert_file("disk0", kSoftware / "abc80_flop/abcbook/abcbook.dsk");
  machine.run(50);
  type(machine, "10 PRINT 1234+1\nSAVE MO0:PROV\n");
  machine.run(300);
  INFO(screen(machine));
  CHECK_FALSE(shows(machine, "FEL"));
  const std::size_t slot = machine.slot("disk0");
  const auto written = machine.session().core().service<emu::MediaBay>()->written(slot, 0);
  REQUIRE(written.has_value());
  CHECK(written->image.size() == 163'840);
  type(machine, "NEW\nLOAD MO0:PROV\n");
  machine.run(200);
  type(machine, "RUN\n");
  machine.run(50);
  CHECK(shows(machine, "1235"));
}

TEST_CASE("ABC 80 without drives names the ones a disk needs", "[abc80][disk]") {
  TestMachine machine("abc80", "abc80");
  constexpr std::size_t kDoubleSided = 655'360;
  try {
    machine.insert("disk0", std::vector<std::uint8_t>(kDoubleSided, 0xE5), "x.img");
    FAIL("it was taken");
  } catch (const emu::MediaNeedsConfig& error) {
    CHECK(error.preset() == "abc80-abc832");
  }
}

TEST_CASE("ABC 80 takes a program file straight into memory (local)", "[abc80]") {
  // 10 PRINT 77, tokenised by the machine itself, read out and put in again.
  TestMachine writer("abc80", "abc80");
  writer.run(kStartFrames);
  type(writer, "10 PRINT 76+1\n");
  const auto start = static_cast<std::uint16_t>(writer.peek(0xFE1C) | (writer.peek(0xFE1D) << 8));
  const auto end = static_cast<std::uint16_t>(writer.peek(0xFE1E) | (writer.peek(0xFE1F) << 8));
  REQUIRE(end > start);
  std::vector<std::uint8_t> file = {0};
  const auto lines = writer.memory(start, static_cast<std::size_t>(end - start));
  file.insert(file.end(), lines.begin(), lines.end());
  file.push_back(1);
  file.resize(253, 0);

  TestMachine machine("abc80", "abc80");
  machine.insert("program", file, "x.bac");
  machine.run(200);
  type(machine, "RUN\n");
  machine.run(20);
  INFO(screen(machine));
  CHECK(shows(machine, "77"));
}

TEST_CASE("ABC 80 replays from a state (local)", "[abc80][determinism]") {
  const auto keys = [](int frame) -> std::vector<std::string> {
    if (frame % 20 == 5) {
      return {"Key A"};
    }
    return frame % 20 == 12 ? std::vector<std::string>{"Key Return"} : std::vector<std::string>{};
  };
  SECTION("alone") {
    TestMachine machine("abc80", "abc80");
    cores::testing::check_replay(machine, 400, keys);
  }
  SECTION("with drives and the 80-column card") {
    TestMachine machine("abc80", "abc80", {{"disk", std::string("abc830")}, {"tkn80", true}});
    machine.insert_file("disk0", kSoftware / "abc80_flop/abcbook/abcbook.dsk");
    cores::testing::check_replay(machine, 400, keys);
  }
}

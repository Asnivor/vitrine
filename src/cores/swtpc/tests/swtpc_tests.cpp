// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SWTPC 6800: SWTBUG answers on its terminal, FLEX 2 starts from a disk and lists both drives, TSC's BASIC runs
// and saves a program that is then on the written disk, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const std::filesystem::path kDisks = kLocalData / "m6800/swtpc";

std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kDisplaySize = 2048;
  constexpr std::uint8_t kLowBits = 0x7F;
  std::string text;
  for (std::uint16_t address = 0; address < kDisplaySize; ++address) {
    const auto character = static_cast<char>(machine.peek(address, "Terminal RAM") & kLowBits);
    text += character >= ' ' ? character : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "swtpc");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}
// Types and waits until the screen shows the words.
bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  type(machine, script, static_cast<int>(script.size()) * 12 + 20);
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

// FLEX from drive 0, past its question, at its prompt.
void start_flex(TestMachine& machine) {
  machine.insert_file("disk1", kDisks / "FLEX2-35.DSK");
  REQUIRE(machine.run_until([&] { return shows(machine, "$"); }, 200));
  REQUIRE(answers(machine, "D", "DATE (MM,DD,YY)?", 1500));
  REQUIRE(answers(machine, "{Key 1}2,26,79\n", "+++", 600));
  machine.run(60);
}

std::vector<std::string> keys(int frame) {
  return frame % 10 < 4 ? std::vector<std::string>{"Key X"} : std::vector<std::string>{};
}

} // namespace

TEST_CASE("SWTPC 6800: SWTBUG shows memory that it was told to change", "[swtpc][local]") {
  TestMachine machine("swtpc", "");
  REQUIRE(machine.run_until([&] { return shows(machine, "$"); }, 200));
  type(machine, "M0100~30{Key Space}5A", 200);
  INFO(screen(machine));
  CHECK(machine.peek(0x0100, "RAM") == 0x5A);
  check_controls(machine);
  check_replay(machine, 60, keys);
}

TEST_CASE("SWTPC 6800: MIKBUG on the MP-C card changes memory and echoes what is typed", "[swtpc][local]") {
  TestMachine machine("swtpc", "mikbug");
  REQUIRE(machine.run_until([&] { return shows(machine, "*"); }, 300));
  // the card echoes each key, and MIKBUG's space comes before the M's stop bit is over
  REQUIRE(answers(machine, "M{Key 0}100", "*M 0100 ", 600));
  type(machine, "{Key Space}5A", 200);
  INFO(screen(machine));
  CHECK(machine.peek(0x0100, "RAM") == 0x5A);
  check_controls(machine);
  check_replay(machine, 60, keys);
}

TEST_CASE("SWTPC 6800: FLEX 2 starts and lists both drives", "[swtpc][local]") {
  TestMachine machine("swtpc", "");
  machine.insert_file("disk2", kDisks / "MYGAMES.DSK");
  start_flex(machine);
  CHECK(shows(machine, "FLEX 2.0"));
  CHECK(answers(machine, "CAT\n", "SECTORS LEFT", 1500)); // what is typed before the list ends is lost
  machine.run(60);
  CHECK(answers(machine, "CAT 1\n", "SECTORS LEFT = 92", 1800));
  check_replay(machine, 60, keys);
}

TEST_CASE("SWTPC 6800: TSC's BASIC runs a program and saves it to the disk", "[swtpc][local]") {
  TestMachine machine("swtpc", "");
  machine.insert_file("disk2", kDisks / "TSCBASF2.DSK");
  start_flex(machine);
  REQUIRE(answers(machine, "{Key 1}.BASIC\n", "READY", 1500));
  machine.run(60);
  type(machine, "{Key 1}0 PRINT 1300+37\n~30RUN\n", 500);
  INFO(screen(machine));
  CHECK(shows(machine, " 1337"));
  type(machine, "SAVE \"1.T\"\n", 600);
  machine.run(60);
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk2"), 0);
  REQUIRE(written.has_value());
  constexpr std::string_view kEntry("T\0\0\0\0\0\0\0BAS", 11);
  const std::string_view image(reinterpret_cast<const char*>(written->image.data()), written->image.size());
  CHECK(image.find(kEntry) != std::string_view::npos);
}

TEST_CASE("SWTPC 6809: SBUG starts FLEX 9, which lists its disk and keeps a file", "[swtpc][local]") {
  TestMachine machine("swtpc", "mp09");
  machine.insert_file("disk1", kLocalData / "swtpc/deramp/FLEX/6809 FLEX/Disk Image Transfer/FLEX9-2.83-35.DSK");
  REQUIRE(machine.run_until([&] { return shows(machine, "S-BUG 1.8"); }, 300));
  CHECK(shows(machine, "56K"));
  machine.run(20);
  REQUIRE(answers(machine, "U", "Date (MM,DD,YY)?", 1500));
  REQUIRE(answers(machine, "{Key 1}2,28,84\n", "+++", 1500));
  machine.run(60);
  CHECK(answers(machine, "CAT\n", "PCPUT", 3000)); // the last file
  INFO(screen(machine));
  check_controls(machine);
  check_replay(machine, 60, keys);
}

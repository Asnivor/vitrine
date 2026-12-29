// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Philips P2000C: CP/M starts, lists its disk and copies a file; its programs draw and ring; states replay. With
// the real ROMs and disks, which stay local.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "p2000c";

std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 80; ++column) {
      const auto character = machine.peek(static_cast<std::uint16_t>(0x3800 + row * 80 + column), "Terminal RAM");
      text += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
    }
    text += '\n';
  }
  return text;
}

bool wait_for(TestMachine& machine, std::string_view text, int seconds = 30) {
  for (int step = 0; step < seconds * 5; ++step) {
    if (screen(machine).find(text) != std::string::npos) {
      return true;
    }
    machine.run(10);
  }
  return false;
}

void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == '=') {
      machine.press_shifted("Key Left Shift", "Key 0", 4, 6);
      continue;
    }
    machine.press({character == '\n'  ? std::string("Key Return")
                   : character == ' ' ? std::string("Key Space")
                                      : std::string("Key ") + character},
                  4, 6);
  }
}

void start(TestMachine& machine, const char* disk) {
  machine.insert_file("disk1", kDisks / disk);
  const bool started = wait_for(machine, "A>");
  INFO(screen(machine));
  REQUIRE(started);
}

} // namespace

TEST_CASE("P2000C: it asks for a system disk, and starts from one that is put in (local)", "[p2000c][local]") {
  TestMachine machine("p2000c", "");
  REQUIRE(wait_for(machine, "SYSTEM DISK?"));
  machine.insert_file("disk1", kDisks / "p2kc_sys.imd");
  machine.press({"Key Return"});
  CHECK(wait_for(machine, "PHILIPS P2000C     63K CP/M 2.2"));
  CHECK(wait_for(machine, "A>"));
}

TEST_CASE("P2000C: CP/M lists its disk and copies a file to the second drive (local)", "[p2000c][local]") {
  std::vector<std::uint8_t> written;
  {
    TestMachine machine("p2000c", "");
    machine.insert_file("disk2", kDisks / "p2kc_sys.imd");
    start(machine, "p2kc_calcstar.IMD");
    type(machine, "DIR\n");
    CHECK(wait_for(machine, "EXAMPLE  TXT"));
    machine.run(200);
    type(machine, "PIP B:=ED.COM\n");
    machine.run(600);
    const auto after = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk2"), 0);
    INFO(screen(machine));
    REQUIRE(after.has_value());
    written = after->image;
  }
  TestMachine machine("p2000c", "");
  machine.insert("disk2", written, "written.bin");
  start(machine, "p2kc_sys.imd");
  type(machine, "DIR B:ED.COM\n");
  CHECK(wait_for(machine, "B: ED       COM"));
}

TEST_CASE("P2000C: programs run (local)", "[p2000c][local]") {
  struct Program {
    const char* disk;
    const char* line;
    const char* wanted;
  };
  for (const auto& [disk, line, wanted] :
       {Program{"p2kcgame.imd", "MBASIC\n", "34831 Bytes free"}, Program{"p2kcgame.imd", "PAC\n", "PLAYER 4"},
        Program{"P2kgame.imd", "LADDER\n", "Terminal: Philips P2000C"},
        Program{"p2kc_ws.imd", "WS\n", "WordStar  opties"},
        Program{"p2kc_calcstar.IMD", "CS\n", "CalcStar (c) 1981"}}) {
    INFO(line);
    TestMachine machine("p2000c", "");
    start(machine, disk);
    machine.run(20);
    type(machine, line);
    const bool shown = wait_for(machine, wanted);
    INFO(screen(machine));
    CHECK(shown);
  }
}

TEST_CASE("P2000C: Open Access runs on the UCSD p-System, from both its disks (local)", "[p2000c][local]") {
  TestMachine machine("p2000c", "");
  machine.insert_file("disk1", kDisks / "p2kc_oab.imd");
  machine.insert_file("disk2", kDisks / "p2kc_oai.imd");
  CHECK(wait_for(machine, "Today's Date", 60));
  machine.run(100);
  machine.press({"Key Return"}, 4, 6);
  CHECK(wait_for(machine, "Word_Processor"));
}

TEST_CASE("P2000C: Super-Chess draws its letters and its board (local)", "[p2000c][local]") {
  TestMachine machine("p2000c", "");
  start(machine, "P2kgame.imd");
  type(machine, "CHESS\n");
  machine.run(1500);
  CHECK(machine.lit_pixels() > 1000);
  CHECK(machine.lit_pixels() < 5000);
  CHECK(screen(machine).find("CHESS") == std::string::npos); // they are dots
}

TEST_CASE("P2000C: a state taken while a disk is read replays (local)", "[p2000c][local]") {
  TestMachine machine("p2000c", "");
  machine.insert_file("disk1", kDisks / "p2kc_sys.imd");
  machine.run(130);
  cores::testing::check_replay(machine, 300, [](int) { return std::vector<std::string>{}; });
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Agon Light as a whole: MOS and BBC BASIC from a card, programs that start by themselves, the keyboard, the mouse
// and the joysticks as a program sees them, the sound, and states.

#include "cores/agon/programs.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kSecond = 60;
constexpr std::uint32_t kBasicPage = 0x40000; // the 64K that BBC BASIC runs in
constexpr std::uint32_t kNotes = kBasicPage + 0x9000;

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

int ram(TestMachine& machine, std::uint32_t address) {
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(memory != nullptr);
  return memory->peek(address);
}

// Starts a listing from a card. It has the memory from &9000 for its notes.
void start(TestMachine& machine, std::string_view listing, const std::string& name = "test.bas") {
  machine.insert("sd", bytes("1 HIMEM=&8000:?&9000=0\r\n" + std::string(listing)), name);
}

// Machine code with MOS's header for one place in the memory, which leaves a mark.
std::vector<std::uint8_t> program_at(std::uint8_t page) {
  std::vector<std::uint8_t> code(0x4D);
  constexpr std::size_t kHeader = 0x40;
  const std::vector<std::uint8_t> jump{0xC3, kHeader + 5, 0x00, page};
  const std::vector<std::uint8_t> header{'M', 'O', 'S', 0, 1};
  // LD A,&5A: LD (&060000),A: RET
  const std::vector<std::uint8_t> body{0x3E, 0x5A, 0x32, 0x00, 0x00, 0x06, 0xC9};
  std::ranges::copy(jump, code.begin());
  std::ranges::copy(header, code.begin() + kHeader);
  std::ranges::copy(body, code.begin() + kHeader + 5);
  return code;
}
constexpr std::uint32_t kMark = 0x60000;

} // namespace

TEST_CASE("Agon: a card is made for programs only", "[agon]") {
  const auto text = bytes("read me");
  const auto listing = bytes("10 PRINT 1\r\n");
  const auto basic = bytes("BASIC");
  const std::vector<emu::NamedFile> without{{"readme.txt", text}};
  const std::vector<emu::NamedFile> with{{"game/readme.txt", text}, {"game/game.bas", listing}};
  CHECK_FALSE(agon::card_with(without, basic));
  CHECK_FALSE(agon::card_with(with, {})); // nothing to run it with
  const auto card = agon::card_with(with, basic);
  REQUIRE(card);
  CHECK(agon::is_card_image(*card));
}

TEST_CASE("Agon: MOS starts and takes what is typed", "[agon]") {
  for (const std::string model : {"light", "light2", "console8"}) {
    INFO(model);
    TestMachine machine("agon", model);
    check_controls(machine);
    machine.run(4 * kSecond);
    const auto before = machine.picture();
    CHECK(machine.lit_pixels() > 200);
    host::Typist typist(machine.session().core(), "agon");
    typist.type("CREDITS\n");
    while (typist.busy()) {
      auto input = machine.session().make_input();
      typist.fill(input);
      machine.session().run_frame(input);
    }
    machine.run(kSecond);
    CHECK(machine.picture() != before);
  }
}

TEST_CASE("Agon: programs start from a card by themselves", "[agon]") {
  struct Case {
    std::string name;
    std::uint8_t page;
  };
  const std::vector<Case> cases{{"mark.bin", 0x04}, {"my game.bin", 0x04}, {"moslet.bin", 0x0B}};
  for (const Case& one : cases) {
    INFO(one.name);
    TestMachine machine("agon", "light");
    machine.insert("sd", program_at(one.page), one.name);
    CHECK(machine.run_until([&] { return ram(machine, kMark) == 0x5A; }, 6 * kSecond));
  }
  for (const std::string name : {"test.bas", "my test.bas"}) {
    INFO(name);
    TestMachine machine("agon", "light");
    start(machine, "10 ?&9000=6*7\r\n", name);
    CHECK(machine.run_until([&] { return ram(machine, kNotes) == 42; }, 6 * kSecond));
  }
  // A program as BASIC keeps it: each line's length, its number and its text, and an end
  std::vector<std::uint8_t> kept{13, 10, 0};
  std::ranges::copy(std::string_view("?&9000=42\r"), std::back_inserter(kept));
  kept.insert(kept.end(), {0, 0xFF, 0xFF});
  TestMachine machine("agon", "light");
  machine.insert("sd", kept, "test.bbc");
  CHECK(machine.run_until([&] { return ram(machine, kNotes) == 42; }, 6 * kSecond));
}

TEST_CASE("Agon: a program finds its own folder's files", "[agon]") {
  const auto listing = bytes("1 HIMEM=&8000\r\n10 F%=OPENIN(\"data.txt\")\r\n20 ?&9000=BGET#F%\r\n30 CLOSE#F%\r\n");
  const auto data = bytes("Z");
  const auto other = bytes("read me");
  const std::vector<emu::NamedFile> files{
      {"readme.txt", other}, {"the game/data.txt", data}, {"the game/game.bas", listing}};
  TestMachine machine("agon", "light");
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const auto card = bay->merge_files(0, files);
  REQUIRE(card);
  machine.insert("sd", *card, "game.img");
  CHECK(machine.run_until([&] { return ram(machine, kNotes) == 'Z'; }, 6 * kSecond));
}

TEST_CASE("Agon: the keyboard, the joysticks and the mouse reach a program", "[agon]") {
  TestMachine machine("agon", "light");
  // A shift going down gives BASIC a 0
  start(machine, "10 ?&9000=GET:REPEAT A=GET:UNTIL A:?&9001=A\r\n"
                 "20 ?&9002=GET(158):?&9003=GET(162):IF INKEY(0)<>27 GOTO 20\r\n");
  machine.run(4 * kSecond);
  REQUIRE(ram(machine, kNotes) == 0);
  machine.press({"Key A"});
  machine.press_shifted("Key Left Shift", "Key 1");
  machine.run(kSecond / 2);
  CHECK(ram(machine, kNotes) == 'a');
  CHECK(ram(machine, kNotes + 1) == '!');
  CHECK(ram(machine, kNotes + 2) == 0xFF);
  machine.press({"P1 Up", "P2 Right"}, 30, 0);
  CHECK(ram(machine, kNotes + 2) == (0xFF & ~0x02 & ~0x40));
  machine.press({"P1 Fire"}, 30, 0);
  CHECK((ram(machine, kNotes + 3) & 0xF0) == (0xF0 & ~0x20));
  machine.run(30);
  CHECK(ram(machine, kNotes + 2) == 0xFF);
}

TEST_CASE("Agon: the modes give their own sizes, and sound comes out", "[agon]") {
  TestMachine machine("agon", "light");
  start(machine, "10 MODE 8:?&9000=1:A=GET\r\n20 SOUND 0,-15,100,40:MODE 7:?&9000=2:A=GET\r\n30 MODE 0:?&9000=3\r\n");
  const auto wait = [&](int step) {
    REQUIRE(machine.run_until([&] { return ram(machine, kNotes) == step; }, 8 * kSecond));
    machine.run(kSecond / 4);
  };
  wait(1);
  CHECK(machine.session().core().video().width == 320);
  CHECK(machine.session().core().video().height == 240);
  machine.press({"Key Space"}, 4, 0);
  int loudest = 0;
  for (int frame = 0; frame < kSecond; ++frame) {
    machine.run(1);
    for (const auto sample : machine.session().core().audio().samples) {
      loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
    }
  }
  CHECK(loudest > 1000);
  wait(2);
  CHECK(machine.session().core().video().width == 640);
  machine.press({"Key Space"});
  wait(3);
  CHECK(machine.session().core().video().height == 480);
}

TEST_CASE("Agon: a state comes back exactly", "[agon]") {
  TestMachine machine("agon", "light");
  start(machine, "10 MODE 8\r\n20 GCOL 0,RND(15):DRAW RND(1280),RND(1024):PRINT RND;INKEY(0);\r\n"
                 "30 SOUND 1,-10,RND(200),2:GOTO 20\r\n");
  cores::testing::check_replay(machine, 6 * kSecond, [](int frame) {
    return frame % 40 < 8 ? std::vector<std::string>{"Key A", "P1 Up"} : std::vector<std::string>{};
  });
}

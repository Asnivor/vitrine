// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The DVK: its console line, its graphics card and its keyboards by themselves, and with the ROMs the console, BASIC
// and FOCAL in ROM, RT-11 from both kinds of disk with its commands typed, and states that replay.

#include "cores/dvk/console.h"
#include "cores/dvk/graphics.h"
#include "cores/dvk/ie15.h"
#include "cores/dvk/ie15_keyboard.h"
#include "cores/dvk/keyboard.h"
#include "cores/dvk/terminal.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisk = cores::testing::kLocalData / "dvk/disks/rt11sj-games.dsk";

// The text on the terminal, read out of its memory: its lines are 128 bytes long.
std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kCharacters = 0x2000;
  constexpr std::uint16_t kEnd = 0x3800;
  std::string text;
  for (std::uint16_t address = kCharacters; address < kEnd; ++address) {
    const std::uint8_t character = machine.peek(address, "Terminal");
    text += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// The 15IE's: all of its memory, without the bit that marks the other alphabet.
std::string ie15_screen(TestMachine& machine) {
  constexpr std::uint16_t kEnd = 0x1000;
  std::string text;
  for (std::uint16_t address = 0; address < kEnd; ++address) {
    const int character = machine.peek(address, "Terminal") & 0x7F;
    text += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  return text;
}

bool ie15_shows(TestMachine& machine, std::string_view text) {
  return ie15_screen(machine).find(text) != std::string::npos;
}

const std::filesystem::path kDxDisk = cores::testing::kLocalData / "dvk/disks/rt11sj-dx.dsk";

} // namespace

TEST_CASE("DVK console line sends in a character's time and interrupts", "[dvk]") {
  using cores::dvk::Console;
  constexpr std::int64_t kTime = 100;
  Console console(kTime);
  std::uint8_t sent = 0;
  CHECK((console.read(4) & Console::kReady) != 0);
  console.write(4, Console::kEnable, 0);
  CHECK(console.sender_interrupt()); // it was ready
  console.write(6, 'A', 0);
  CHECK_FALSE(console.sender_interrupt());
  CHECK_FALSE(console.catch_up(kTime - 1, sent));
  CHECK(console.catch_up(kTime, sent));
  CHECK(sent == 'A');
  CHECK(console.sender_interrupt());

  console.receive('b');
  CHECK_FALSE(console.receiver_interrupt());
  console.write(0, Console::kEnable, 0);
  CHECK(console.receiver_interrupt());
  CHECK(console.read(2) == 'b');
  CHECK((console.read(0) & Console::kReady) == 0);
}

TEST_CASE("DVK graphics card shows a byte's lowest bit first, two dots wide", "[dvk]") {
  using cores::dvk::Graphics;
  auto graphics = std::make_unique<Graphics>();
  graphics->power_on();
  graphics->write_low(4, 51); // the second line's second byte
  graphics->write_high(4, 0);
  graphics->write_low(2, 0x02);
  graphics->write_high(0, 0x80);
  CHECK(graphics->shown());
  CHECK_FALSE(graphics->hides_text());
  CHECK(graphics->read(2, 0) == 0x02);
  constexpr int kPitch = 2 * Graphics::kWidth;
  std::vector<std::uint8_t> dots(static_cast<std::size_t>(kPitch) * Graphics::kHeight);
  graphics->draw(dots, kPitch);
  CHECK(dots[kPitch + 17] == 0);
  CHECK(dots[kPitch + 18] == 1);
  CHECK(dots[kPitch + 19] == 1);
  CHECK(dots[kPitch + 20] == 0);
}

TEST_CASE("DVK keyboard sends a shift before its key and says when all are up", "[dvk]") {
  emu::ControllerDefinition controller("DVK");
  cores::dvk::Keyboard keyboard(controller);
  keyboard.reset();
  emu::InputFrame input(controller);
  input.set_pressed(*controller.find_button("Key Shift"), true);
  input.set_pressed(*controller.find_button("Key 1"), true);
  keyboard.sample(input);
  CHECK(keyboard.next() == 0xAE);
  CHECK(keyboard.next() == 0xC0);
  CHECK(keyboard.next() == -1);
  for (int frame = 0; frame < 30; ++frame) {
    keyboard.sample(input);
  }
  CHECK(keyboard.next() == 0xB4); // it repeats
  keyboard.reset();
  keyboard.sample(input);
  static_cast<void>(keyboard.next());
  static_cast<void>(keyboard.next());
  keyboard.sample(emu::InputFrame(controller));
  CHECK(keyboard.next() == 0xB3);
}

TEST_CASE("DVK's 15IE keyboard gives the PROM's codes, by the alphabet and the shifts", "[dvk]") {
  emu::ControllerDefinition controller("DVK");
  cores::dvk::Ie15Keyboard keyboard(controller);
  const auto code = [&](std::initializer_list<const char*> names, bool latin) {
    keyboard.reset();
    emu::InputFrame input(controller);
    for (const char* name : names) {
      input.set_pressed(*controller.find_button(name), true);
    }
    keyboard.sample(input, latin);
    return keyboard.next();
  };
  CHECK(code({"Key A"}, true) == 'A');
  CHECK(code({"Key A"}, false) == 'a');
  CHECK(code({"Key A", "Key Shift"}, true) == 'a');
  CHECK(code({"Key C", "Key Ctrl"}, true) == 3);
  CHECK(code({"Key 1", "Key Shift"}, true) == '!');
  CHECK(code({"Key Enter"}, true) == 0x0D);
  CHECK(code({"Key Keypad 7"}, true) == ('7' | cores::dvk::Ie15Terminal::kKeypadKey));
  CHECK(code({"Key Up"}, true) == (0x1C | cores::dvk::Ie15Terminal::kKeypadKey));
  // a key held repeats, after a while
  emu::InputFrame held(controller);
  held.set_pressed(*controller.find_button("Key B"), true);
  keyboard.reset();
  keyboard.sample(held, true);
  CHECK(keyboard.next() == 'B');
  for (int frame = 0; frame < 20; ++frame) {
    keyboard.sample(held, true);
  }
  CHECK(keyboard.next() == -1);
  for (int frame = 0; frame < 20; ++frame) {
    keyboard.sample(held, true);
  }
  CHECK(keyboard.next() == 'B');
}

TEST_CASE("DVK-1 starts BASIC in ROM and does a sum (local)", "[dvk][local]") {
  TestMachine machine("dvk", "dvk-1");
  const auto video = machine.session().core().video();
  CHECK(video.width == 800);
  CHECK(video.height == 275);
  const bool started = machine.run_until([&] { return ie15_shows(machine, "dwk nc"); }, 500);
  INFO(ie15_screen(machine));
  REQUIRE(started);
  cores::testing::check_controls(machine);
  machine.run(20);
  machine.type("\n");
  machine.run(100);
  machine.type("PRINT 86/2\n");
  const bool done = machine.run_until([&] { return ie15_shows(machine, " 43 "); }, 200);
  INFO(ie15_screen(machine));
  CHECK(done);
}

TEST_CASE("DVK-1 starts FOCAL in ROM (local)", "[dvk][local]") {
  TestMachine machine("dvk", "dvk-1", {{"rom", "focal"}});
  const bool started = machine.run_until([&] { return ie15_shows(machine, "gotownostx"); }, 1000);
  INFO(ie15_screen(machine));
  CHECK(started);
}

TEST_CASE("DVK-1 stops in its console and echoes what is typed (local)", "[dvk][local]") {
  TestMachine machine("dvk", "dvk-1", {{"start", "console"}});
  machine.run(150);
  machine.type("1000/");
  machine.run(20);
  INFO(ie15_screen(machine));
  CHECK(ie15_shows(machine, "1000/"));
}

TEST_CASE("DVK-2 starts RT-11 from an 8-inch disk and lists it (local)", "[dvk][local]") {
  TestMachine machine("dvk", "dvk-2");
  machine.insert_file("disk1", kDxDisk);
  const bool started = machine.run_until([&] { return ie15_shows(machine, "RT-11"); }, 2000);
  INFO(ie15_screen(machine));
  REQUIRE(started);
  machine.run(500);
  machine.type("DIR\n");
  const bool listed = machine.run_until([&] { return ie15_shows(machine, "Free blocks"); }, 4000);
  INFO(ie15_screen(machine));
  CHECK(listed);
}

TEST_CASE("DVK-1 and DVK-2 states replay the same (local)", "[dvk][local]") {
  const auto play = [](int frame) -> std::vector<std::string> {
    return frame > 250 && frame < 290 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  };
  SECTION("BASIC") {
    TestMachine machine("dvk", "dvk-1");
    cores::testing::check_replay(machine, 500, play);
  }
  SECTION("a disk") {
    TestMachine machine("dvk", "dvk-2");
    machine.insert_file("disk1", kDxDisk);
    cores::testing::check_replay(machine, 500, play);
  }
}

TEST_CASE("DVK stops in its console and echoes what is typed (local)", "[dvk][local]") {
  TestMachine machine("dvk", "dvk-3", {{"start", "console"}});
  const auto video = machine.session().core().video();
  CHECK(video.width == 800);
  CHECK(video.height == 286);
  machine.run(150);
  cores::testing::check_controls(machine);
  machine.type("1000/");
  machine.run(20);
  INFO(screen(machine));
  CHECK(shows(machine, "1000/"));
}

TEST_CASE("DVK starts RT-11 from a disk and lists it (local)", "[dvk][local]") {
  TestMachine machine("dvk", "dvk-3");
  machine.insert_file("disk1", kDisk);
  const bool started = machine.run_until([&] { return shows(machine, "RT-11"); }, 1500);
  INFO(screen(machine));
  REQUIRE(started);
  machine.run(250);
  machine.type("DIR\n");
  const bool listed = machine.run_until([&] { return shows(machine, "Free blocks"); }, 3000);
  INFO(screen(machine));
  CHECK(listed);
}

TEST_CASE("DVK states replay the same (local)", "[dvk][local]") {
  TestMachine machine("dvk", "dvk-3");
  machine.insert_file("disk1", kDisk);
  cores::testing::check_replay(machine, 700, [](int frame) -> std::vector<std::string> {
    return frame > 400 && frame < 440 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

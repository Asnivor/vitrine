// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The DVK: its console line, its graphics card and its keyboard by themselves, and with the ROMs the console, RT-11 from
// disk with its commands typed, and states that replay.

#include "cores/dvk/console.h"
#include "cores/dvk/graphics.h"
#include "cores/dvk/keyboard.h"
#include "cores/dvk/terminal.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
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

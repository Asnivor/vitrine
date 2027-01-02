// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari2600/controllers.h"
#include "cores/shared/tests/test_machine.h"
#include "emu/controller.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::atari2600::Controller;
using cores::atari2600::Controllers;
using cores::atari2600::recognise;
using cores::testing::TestMachine;

const std::filesystem::path kGames = cores::testing::kLocalData / "a2600/unpacked";
constexpr std::int32_t kFrame = 19'912;
constexpr std::uint8_t kAllIn = 0xFF; // port A with every line an input

// Controllers with a host's mouse at both ports.
struct Ports {
  Ports(Controller left, Controller right) {
    controllers.plug({left, right}, false, false);
    controllers.end_frame(kFrame);
  }
  void mouse(std::int32_t x, std::int32_t y) {
    emu::InputFrame input = emu::InputFrame(definition);
    input.set_axis(*definition.find_axis("P1 Mouse X"), x);
    input.set_axis(*definition.find_axis("P1 Mouse Y"), y);
    controllers.sample(input);
  }
  void hold(const std::vector<std::string>& names) {
    emu::InputFrame input = emu::InputFrame(definition);
    for (const std::string& name : names) {
      input.set_pressed(*definition.find_button(name), true);
    }
    controllers.sample(input);
  }
  // The left port's pins at so many points of the frame, each written once as it changes.
  std::vector<unsigned> left_through_frame() {
    std::vector<unsigned> seen;
    for (std::int32_t cycle = 0; cycle <= kFrame; cycle += 8) {
      controllers.follow(cycle, false);
      const unsigned pins = controllers.port_a(kAllIn) >> 4;
      if (seen.empty() || seen.back() != pins) {
        seen.push_back(pins);
      }
    }
    return seen;
  }

  emu::ControllerDefinition definition{"test"};
  Controllers controllers{definition, {true, true}};
};

} // namespace

TEST_CASE("Atari 2600: a trak-ball tells its way and its steps, evenly through the frame", "[atari2600]") {
  Ports ports(Controller::TrakBall, Controller::Joystick);
  CHECK(ports.controllers.turning());
  ports.mouse(10, 0); // four steps
  const auto right = ports.left_through_frame();
  REQUIRE(right.size() == 5);
  for (std::size_t i = 0; i < right.size(); ++i) {
    CHECK((right[i] & 1) != 0);                           // to the right
    CHECK(((right[i] >> 1) & 1) == (i % 2 == 0 ? 0 : 1)); // a change for each step
    CHECK((right[i] & 0xC) == (right[0] & 0xC));          // not up or down
  }
  ports.mouse(-10, 0);
  const auto left = ports.left_through_frame();
  REQUIRE(left.size() == 5);
  CHECK((left[0] & 1) == 0);
  ports.mouse(0, -10);
  const auto up = ports.left_through_frame();
  REQUIRE(up.size() == 5);
  CHECK((up[0] & 4) == 0);
  ports.mouse(0, 0);
  CHECK(ports.left_through_frame().size() == 1);
}

TEST_CASE("Atari 2600: a mouse's two phases go round one way or the other", "[atari2600]") {
  const bool amiga = GENERATE(false, true);
  Ports ports(amiga ? Controller::AmigaMouse : Controller::AtariMouse, Controller::Joystick);
  ports.mouse(5, 0); // four steps: once round
  const auto right = ports.left_through_frame();
  ports.mouse(-5, 0);
  auto left = ports.left_through_frame();
  REQUIRE(right.size() == 5);
  CHECK(right.front() == right.back());
  CHECK(std::set<unsigned>(right.begin(), right.end()).size() == 4);
  std::reverse(left.begin(), left.end());
  CHECK(left == right);
}

TEST_CASE("Atari 2600: a stick turns a trak-ball that no mouse was chosen for", "[atari2600]") {
  emu::ControllerDefinition definition{"test"};
  Controllers controllers(definition);
  CHECK_FALSE(definition.find_axis("P1 Mouse X").has_value());
  controllers.plug({Controller::TrakBall, Controller::Joystick}, false, false);
  controllers.end_frame(kFrame);
  emu::InputFrame input = emu::InputFrame(definition);
  input.set_pressed(*definition.find_button("P1 Right"), true);
  std::set<unsigned> seen;
  for (int frame = 0; frame < 4; ++frame) {
    controllers.sample(input);
    for (const std::int32_t cycle : {0, kFrame / 2, kFrame}) {
      controllers.follow(cycle, false);
      seen.insert(controllers.port_a(kAllIn) >> 4);
    }
  }
  CHECK(seen.size() == 2);
}

TEST_CASE("Atari 2600: the MindLink sends its place by sixteen bits", "[atari2600]") {
  Ports ports(Controller::Joystick, Controller::MindLink);
  const auto message = [&] {
    std::uint32_t value = 0;
    for (int bit = 0; bit < 16; ++bit) {
      const std::uint8_t pins = ports.controllers.port_a(kAllIn);
      CHECK((pins & 4) == 0);
      value |= ((pins >> 3) & 1u) << bit;
      ports.controllers.drive(kAllIn, true);
    }
    return value;
  };
  ports.hold({});
  const std::uint32_t middle = message();
  CHECK(middle > 0x3000);
  CHECK(middle < 0x4000);
  for (int frame = 0; frame < 80; ++frame) {
    ports.hold({"P2 Left"});
  }
  CHECK(message() == 0x0C00);
  ports.hold({"P2 Button"});
  CHECK(message() == 0x8C00);
}

TEST_CASE("Atari 2600: two QuadTaris have four players, the second ones while the paddles are held low",
          "[atari2600]") {
  Ports ports(Controller::QuadTari, Controller::QuadTari);
  using Pull = devices::Tia::Pot::Pull;
  CHECK(ports.controllers.pot(0, kAllIn).pull == Pull::Down);
  CHECK(ports.controllers.pot(1, kAllIn).pull == Pull::Up);
  ports.hold({"P1 Up", "P2 Down", "P3 Left", "P4 Right", "P3 Button"});
  ports.controllers.follow(0, false);
  CHECK(ports.controllers.port_a(kAllIn) == 0xED);
  CHECK_FALSE(ports.controllers.trigger(0, kAllIn));
  ports.controllers.follow(0, true);
  CHECK(ports.controllers.port_a(kAllIn) == 0xB7);
  CHECK(ports.controllers.trigger(0, kAllIn));
  CHECK_FALSE(ports.controllers.trigger(1, kAllIn));
}

TEST_CASE("Atari 2600: a SaveKey keeps what a program wrote", "[atari2600]") {
  constexpr std::uint8_t kClock = 8;
  constexpr std::uint8_t kData = 4;
  Ports ports(Controller::Joystick, Controller::SaveKey);
  Controllers& c = ports.controllers;
  const auto lines = [&](bool clock, bool data) {
    c.drive(static_cast<std::uint8_t>(0xF3 | (clock ? kClock : 0) | (data ? kData : 0)), true);
  };
  const auto start = [&] {
    lines(true, true);
    lines(true, false);
    lines(false, false);
  };
  const auto send = [&](unsigned value) {
    for (int bit = 7; bit >= 0; --bit) {
      const bool data = ((value >> bit) & 1) != 0;
      lines(false, data);
      lines(true, data);
      lines(false, data);
    }
    lines(false, true);
    lines(true, true);
    const bool heard = (c.port_a(kAllIn) & kData) == 0;
    lines(false, true);
    return heard;
  };
  start();
  CHECK(send(0xA0));
  CHECK(send(0x12));
  CHECK(send(0x34));
  CHECK(send(0x5A));
  lines(false, false);
  lines(true, false);
  lines(true, true); // the stop
  const auto kept = c.save_ram();
  REQUIRE(kept.size() == Controllers::kSaveKeyBytes);
  CHECK(kept[0x1234] == 0x5A);

  Ports other(Controller::Joystick, Controller::Joystick);
  CHECK(other.controllers.save_ram().empty());
  other.controllers.load_save_ram(kept);
  other.controllers.plug({Controller::Joystick, Controller::SaveKey}, false, false);
  CHECK(other.controllers.save_ram()[0x1234] == 0x5A);
}

TEST_CASE("Atari 2600: the MindLink's games are known and hear it (local)", "[atari2600]") {
  for (const char* file : {"bionicbr.bin", "bionicbr_2.bin", "telepath.bin"}) {
    DYNAMIC_SECTION(file) {
      if (!std::filesystem::exists(kGames / file)) {
        SKIP("Local software is missing: " << file);
      }
      CHECK(recognise(cores::testing::read_file(kGames / file)).controllers[1] == Controller::MindLink);
    }
  }
}

TEST_CASE("Atari 2600: Telepathy follows the MindLink (local)", "[atari2600]") {
  if (!std::filesystem::exists(kGames / "telepath.bin")) {
    SKIP("Local software is missing");
  }
  constexpr std::uint16_t kPlace = 0xDE; // the high byte of the last message
  TestMachine machine("atari2600", "vcs");
  machine.insert_file("cartridge", kGames / "telepath.bin");
  machine.run(60);
  machine.press({"Reset"}, 10, 60);
  machine.press({"P1 Button"}, 20, 200);
  machine.press({"P2 Right"}, 60, 0);
  const int right = machine.peek(kPlace);
  machine.press({"P2 Left"}, 30, 0);
  const int left = machine.peek(kPlace);
  CHECK(right > 0x50);
  CHECK(right < 0x66);
  CHECK(left > 0x26);
  CHECK(left < right);
}

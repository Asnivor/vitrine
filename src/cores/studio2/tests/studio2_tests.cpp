// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "cores/studio2/buzzer.h"
#include "cores/studio2/cartridge.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::studio2::Buzzer;
using cores::studio2::Cartridge;
using cores::studio2::Socket;
using cores::testing::TestMachine;

const std::filesystem::path kCartridges = cores::testing::kLocalData / "studio2/unpacked";

} // namespace

TEST_CASE("Studio II: cartridges", "[studio2]") {
  Cartridge cartridge;
  CHECK_FALSE(cartridge.answers(0x0400));

  SECTION("one ROM switches off all of the console's games") {
    cartridge.insert(std::vector<std::uint8_t>(0x200, 0x12), Socket::Rca);
    CHECK(cartridge.read(0x05FF) == 0x12);
    CHECK(cartridge.answers(0x0600));
    CHECK(cartridge.read(0x0600) == 0xFF);
    CHECK_FALSE(cartridge.answers(0x0C00));
    cartridge.insert({}, Socket::Rca);
    CHECK_FALSE(cartridge.answers(0x0400));
  }
  SECTION("two") {
    std::vector<std::uint8_t> image(0x800, 0x12);
    std::fill(image.begin() + 0x400, image.end(), std::uint8_t{0x34});
    cartridge.insert(image, Socket::Rca);
    CHECK(cartridge.read(0x07FF) == 0x12);
    CHECK_FALSE(cartridge.answers(0x0800));
    CHECK(cartridge.read(0x0C00) == 0x34);
    CHECK(cartridge.answers(0x0FFF));
  }
  SECTION("Toshiba's") {
    cartridge.insert(std::vector<std::uint8_t>(0x800, 0x12), Socket::Toshiba);
    CHECK_FALSE(cartridge.answers(0x07FF));
    CHECK(cartridge.read(0x0800) == 0x12);
    CHECK(cartridge.read(0x0FFF) == 0x12);
    CHECK_FALSE(cartridge.answers(0x1000));
  }
  SECTION("an ST2 file") {
    std::vector<std::uint8_t> image(0x400);
    image[0] = 'R';
    image[1] = 'C';
    image[2] = 'A';
    image[3] = '2';
    image[4] = 4;
    image[64] = 0x05;
    image[65] = 0x0D;
    image[66] = 0x09; // the console's memory is there
    std::fill_n(image.begin() + 0x100, 0x100, std::uint8_t{0x12});
    std::fill_n(image.begin() + 0x200, 0x100, std::uint8_t{0x34});
    CHECK_NOTHROW(Cartridge::check(image, Socket::Rca));
    CHECK_THROWS(Cartridge::check(image, Socket::Toshiba));
    cartridge.insert(image, Socket::Rca);
    CHECK(cartridge.read(0x0400) == 0xFF);
    CHECK(cartridge.read(0x0500) == 0x12);
    CHECK(cartridge.read(0x0D00) == 0x34);
    CHECK_FALSE(cartridge.answers(0x0C00));
    CHECK_FALSE(cartridge.answers(0x0900));
    image[64] = 0x01;
    image[65] = 0x02;
    CHECK_THROWS(Cartridge::check(image, Socket::Rca));
    image.resize(0x180); // cut short
    CHECK_THROWS(Cartridge::check(image, Socket::Rca));
  }
  SECTION("not one") {
    CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>{}, Socket::Rca));
    CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>(0x801), Socket::Rca));
  }
}

TEST_CASE("Studio II: a note is about 600 Hz, and outlasts Q", "[studio2]") {
  constexpr int kClockHz = 1'760'000;
  constexpr int kRate = 48'000;
  constexpr int kFrame = kClockHz / 50;
  constexpr int kLevel = 10'000;
  devices::StereoSynth synth;
  synth.set_rates(kClockHz, kRate);
  Buzzer buzzer;
  std::vector<int> sound;
  const auto frame = [&](bool q) {
    buzzer.set_q(q);
    for (int time = 0; time < kFrame; time += Buzzer::kStepClocks) {
      buzzer.step(synth, static_cast<std::uint32_t>(time), kLevel);
    }
    const auto samples = synth.end_frame(kFrame);
    for (std::size_t at = 0; at < samples.size(); at += 2) {
      sound.push_back(samples[at]);
    }
  };
  // Each time the timer pulls its output down, the loudspeaker gets by far the greatest kick.
  const auto kicks = [&](std::size_t from, std::size_t to) {
    int count = 0;
    bool down = false;
    for (std::size_t at = from; at < std::min(to, sound.size()); ++at) {
      const bool now = sound[at] < -kLevel / 5;
      count += now && !down ? 1 : 0;
      down = now;
    }
    return count;
  };

  frame(false);
  CHECK(std::ranges::all_of(sound, [](int sample) { return sample == 0; }));
  for (int count = 0; count < 50; ++count) {
    frame(true);
  }
  const std::size_t start = kRate / 50;
  const int second = kicks(start, start + kRate);
  CHECK(second > 480); // the control pin is held up while Q is high, which lowers it from 600
  CHECK(second < 610);
  frame(false);
  frame(false);
  frame(false);
  const std::size_t end = start + kRate;
  CHECK(kicks(end, end + kRate / 100) >= 4); // on for 10 ms at least
  CHECK(kicks(end + kRate / 25, sound.size()) == 0);
  CHECK(std::abs(sound.back()) <= 2);
}

TEST_CASE("Studio II: the memory answers wherever address line 9 is low (local)", "[studio2]") {
  TestMachine machine("studio2", "studio2");
  machine.run(30);
  for (const std::uint16_t address : std::initializer_list<std::uint16_t>{0x0801, 0x0912, 0x09F0}) {
    CHECK(machine.peek(address) == machine.peek(static_cast<std::uint16_t>(address + 0x0400)));
    CHECK(machine.peek(address) == machine.peek(static_cast<std::uint16_t>(address + 0x8000)));
    CHECK(machine.peek(static_cast<std::uint16_t>(address + 0x0200)) == 0xFF);
  }
}

TEST_CASE("Studio II: each console's own games come up (local)", "[studio2]") {
  // Freeway is in the first two, where the third has a card game; and Doodle's one dot isn't looked for
  for (const char* model : {"studio2", "visicom", "mpt02"}) {
    for (const char* game : {"P1 4", std::string_view(model) == "visicom" ? "P1 2" : "P1 3"}) {
      DYNAMIC_SECTION(model << ", " << game) {
        TestMachine machine("studio2", model);
        machine.run(60);
        machine.press({"Clear"});
        machine.run(30);
        const auto before = machine.picture();
        machine.press({game});
        machine.run(120);
        CHECK(machine.rows_changed(before) > 8);
      }
    }
  }
}

TEST_CASE("Studio II: cartridges run (local)", "[studio2]") {
  struct Game {
    const char* file;
    const char* model;
    const char* key;
  };
  constexpr Game kGames[] = {{"spacewar.bin", "studio2", "P1 1"},        {"baseball.bin", "studio2", "P1 0"},
                             {"asteroids.bin", "studio2", "P1 5"},       {"scramble.bin", "studio2", "P1 5"},
                             {"starwars.bin", "mpt02", "P1 1"},          {"pinball.bin", "mpt02", "P1 1"},
                             {"invaders.bin", "studio2", "P1 1"},        {"visicom/gambler2.bin", "visicom", "P1 5"},
                             {"visicom/spacecom.bin", "visicom", "P1 5"}};
  for (const Game& game : kGames) {
    DYNAMIC_SECTION(game.file) {
      TestMachine machine("studio2", game.model);
      machine.insert_file("cartridge", kCartridges / game.file);
      machine.run(60);
      machine.press({game.key});
      machine.run(180);
      CHECK(machine.lit_pixels() > 80);
    }
  }
}

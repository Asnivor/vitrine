// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "cores/vc4000/effects.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kGames = cores::testing::kLocalData / "vc4000/unpacked";

} // namespace

TEST_CASE("VC 4000: the effects register's four volumes, and an explosion that dies away", "[vc4000]") {
  cores::vc4000::Effects effects;
  effects.write(0x04);
  const int loud = effects.line(true, false);
  CHECK(loud > 0);
  CHECK(effects.line(false, false) == 0);
  effects.write(0x84);
  CHECK(effects.line(true, false) == loud * 40 / 100);
  effects.write(0x00);
  CHECK(effects.line(true, false) == 0);
  effects.write(0x10);
  for (int line = 0; line < 100; ++line) {
    static_cast<void>(effects.line(false, true));
  }
  effects.write(0x00);
  const auto loudest = [&](int lines) {
    int most = 0;
    for (int line = 0; line < lines; ++line) {
      most = std::max(most, effects.line(false, true));
    }
    return most;
  };
  const int first = loudest(1'000);
  static_cast<void>(loudest(10'000));
  CHECK(loudest(1'000) < first / 3);
  static_cast<void>(loudest(150'000));
  CHECK(loudest(1'000) == 0);
}

TEST_CASE("VC 4000: the keypads, the sticks and what isn't there", "[vc4000]") {
  TestMachine machine("vc4000", "vc4000");
  machine.run(2);
  CHECK(machine.peek(0x1E88) == 0x0F);
  machine.press({"P1 4"}, 2, 0);
  CHECK(machine.peek(0x1E88) == 0x4F);
  CHECK(machine.peek(0x1688) == 0x4F);
  machine.press({"Start", "Select"}, 2, 0);
  CHECK(machine.peek(0x1E8B) == 0xCF);
  CHECK(machine.peek(0x1E83) == 0x0F);
  CHECK(machine.peek(0x0000) == 0xFF);
}

TEST_CASE("VC 4000: games show something and take their keys (local)", "[vc4000]") {
  for (const char* game : {"airseaba.bin", "boxing.bin", "chess2.bin", "invaders.bin", "soccer.bin", "mnstrman.bin",
                           "database-munchcrn.bin", "h21-comefrut.bin", "rwtrntcs-sportwld.bin"}) {
    DYNAMIC_SECTION(game) {
      TestMachine machine("vc4000", "vc4000");
      machine.insert_file("cartridge", kGames / game);
      machine.run(60);
      machine.press({"Start"}, 10, 60);
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("VC 4000: a game replays after going back to a state (local)", "[vc4000][determinism]") {
  TestMachine machine("vc4000", "vc4000");
  machine.insert_file("cartridge", kGames / "invaders.bin");
  machine.run(60);
  machine.press({"Start"}, 10, 30);
  cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
    return frame % 40 < 20 ? std::vector<std::string>{"P1 Left"} : std::vector<std::string>{"P1 Right", "P1 2"};
  });
}

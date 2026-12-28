// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Microvision with its cartridges, which are local. Our test ROMs (tests/roms/microvision) cover the wiring
// without.

#include "cores/microvision/cartridges.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kCartridges = cores::testing::kLocalData / "microvision";

// How many of the 256 dots are dark, looked at in their middles.
int dark_dots(TestMachine& machine) {
  constexpr int kSide = 688;
  constexpr int kMargin = 24;
  constexpr int kDot = 40;
  const auto picture = machine.picture();
  REQUIRE(picture.size() == static_cast<std::size_t>(kSide) * static_cast<std::size_t>(kSide));
  int dark = 0;
  for (int dot = 0; dot < 256; ++dot) {
    const int x = kMargin + dot % 16 * kDot + kDot / 2;
    const int y = kMargin + dot / 16 * kDot + kDot / 2;
    dark += (picture[static_cast<std::size_t>(y * kSide + x)] & 0xFF) < 100 ? 1 : 0;
  }
  return dark;
}

} // namespace

TEST_CASE("Microvision: a cartridge that isn't known is told by its size", "[microvision]") {
  using namespace cores::microvision;
  const std::vector<std::uint8_t> image(kTms1100Size, 0);
  CHECK(read_cartridge(image).chip == Chip::Tms1100);
  CHECK(read_cartridge(image).clock_hz == 500'000);
  CHECK(read_cartridge(std::span(image).first(kI8021Size)).chip == Chip::I8021);
}

TEST_CASE("Microvision: without a cartridge the display stays clear", "[microvision]") {
  TestMachine machine("microvision", "");
  machine.run(30);
  CHECK(dark_dots(machine) == 0);
}

TEST_CASE("Microvision: every cartridge shows something and answers its buttons", "[microvision]") {
  for (const char* name :
       {"alienrdr", "baseball", "blckbstr", "bowling", "connect4", "connect48021", "cosmichu", "mindbstr", "phsrstrk",
        "pinball", "seaduel", "sprblock", "tetris", "tetris8021", "vegasslt", "microbrd"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("microvision", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      int most = 0;
      for (int turn = 0; turn < 24; ++turn) {
        machine.press({"P1 Button " + std::to_string(turn % 12 + 1)}, 10, 10);
        most = std::max(most, dark_dots(machine));
      }
      CHECK(most > 3);
      CHECK(most < 250);
    }
  }
}

TEST_CASE("Microvision: Block Buster's paddle follows the knob", "[microvision]") {
  TestMachine machine("microvision", "");
  machine.insert_file("cartridge", kCartridges / "blckbstr.bin");
  machine.run(60);
  for (int button : {5, 6, 4, 11, 11}) {
    machine.press({"P1 Button " + std::to_string(button)}, 12, 20);
  }
  const auto middle = machine.picture();
  machine.press({"P1 Knob Left"}, 40, 20);
  const auto left = machine.picture();
  CHECK(machine.rows_changed(middle) > 10);
  machine.press({"P1 Knob Right"}, 60, 20);
  CHECK(machine.rows_changed(left) > 10);
}

TEST_CASE("Microvision: the same after going back to a state", "[microvision][determinism]") {
  for (const char* name : {"blckbstr", "connect48021"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("microvision", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      cores::testing::check_replay(machine, 400, [](int frame) {
        return frame % 24 < 8 ? std::vector<std::string>{"P1 Button " + std::to_string(frame / 24 % 12 + 1)}
                              : std::vector<std::string>{"P1 Knob Right"};
      });
    }
  }
}

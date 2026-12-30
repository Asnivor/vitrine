// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VideoBrain: its built-in programs come up, cartridges run, the joysticks move something, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "cores/videobrain/cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
using cores::videobrain::Cartridge;

const std::filesystem::path kCartridges = cores::testing::kLocalData / "usgames/vidbrain";
constexpr const char* kModel = "101";
constexpr int kStartFrames = 120;

} // namespace

TEST_CASE("VideoBrain cartridge boards", "[videobrain]") {
  constexpr std::size_t kPart = 0x800;
  const auto numbered = [](std::size_t parts) {
    std::vector<std::uint8_t> image(parts * kPart);
    for (std::size_t index = 0; index < image.size(); ++index) {
      image[index] = static_cast<std::uint8_t>(index / kPart + 1);
    }
    return image;
  };
  Cartridge cartridge;
  CHECK(cartridge.read(0x1000) == 0);

  SECTION("a plain one") {
    cartridge.insert(numbered(1));
    CHECK(cartridge.read(0x1000) == 1);
    CHECK(cartridge.read(0x1800) == 1);
    cartridge.insert(numbered(2));
    CHECK(cartridge.read(0x1800) == 2);
    CHECK(cartridge.read(0x3000) == 0);
    cartridge.write(0x1800, 99);
    CHECK(cartridge.read(0x1800) == 2);
  }
  SECTION("the Computational Language") {
    cartridge.insert(numbered(7));
    CHECK(cartridge.read(0x1000) == 1);
    CHECK(cartridge.read(0x1800) == 2);
    cartridge.write(0x1C05, 0x5A);
    CHECK(cartridge.read(0x1C05) == 0x5A);
    CHECK(cartridge.read(0x3000) == 3);
    CHECK(cartridge.read(0x3800) == 4);
    cartridge.write(0x1001, 0x00);
    CHECK(cartridge.read(0x3000) == 5);
    CHECK(cartridge.read(0x3800) == 7);
    cartridge.write(0x100F, 0xFF);
    CHECK(cartridge.read(0x3800) == 6);
  }
  SECTION("the Information Manager") {
    cartridge.insert(numbered(3));
    CHECK(cartridge.read(0x1000) == 1);
    CHECK(cartridge.read(0x3000) == 2);
    CHECK(cartridge.read(0x3800) == 3);
    cartridge.write(0x1900, 0x77);
    CHECK(cartridge.read(0x1900) == 0x77);
  }
  SECTION("not one") {
    CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>(1000)));
    CHECK_NOTHROW(Cartridge::check(numbered(2)));
  }
}

TEST_CASE("VideoBrain comes up (local)", "[videobrain]") {
  TestMachine machine("videobrain", kModel);
  cores::testing::check_controls(machine);
  machine.run(kStartFrames);
  CHECK(machine.lit_pixels() > 500);
  const auto before = machine.session().digest();
  machine.press({"Key Next"});
  machine.run(30);
  CHECK(machine.session().digest() != before);
}

TEST_CASE("VideoBrain cartridges run (local)", "[videobrain]") {
  for (const char* file : {"blckjack/blackjack-en05.bin", "checkers/checkers-en04.bin", "gladiatr/gladiator-en01.bin",
                           "pinball/pinball-en02.bin", "tennis/tennis-en03.bin", "wrdwise1/wordwise1-ed03.bin"}) {
    TestMachine machine("videobrain", kModel);
    INFO(file);
    machine.insert_file("cartridge", kCartridges / file);
    machine.run(kStartFrames);
    CHECK(machine.lit_pixels() > 500);
  }
}

// A database of one record goes to the tape, and comes back from it on another machine.
TEST_CASE("VideoBrain: the Information Manager and the Expander 1's recorders (local)", "[videobrain][tape]") {
  const auto enter = [](TestMachine& machine, std::string_view text, const char* ending = "Key Next") {
    for (const char letter : text) {
      machine.press({letter == ' ' ? std::string("Key Space") : std::string("Key ") + letter});
      machine.run(10);
    }
    machine.press({ending});
    machine.run(60);
  };
  const auto cartridge = kCartridges / "infoman/infoman.bin";
  constexpr int kTapeFrames = 2000; // half a minute, most of it the leader

  TestMachine writer("videobrain", kModel);
  writer.insert_file("cartridge", cartridge);
  const auto blank = writer.session().core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  writer.insert("tape2", blank->image, "blank.csw");
  writer.run(300);
  writer.press({"Record Tape 2"});
  enter(writer, "ENTER");
  enter(writer, "TEST");
  enter(writer, "ITEM");
  enter(writer, "", "Key Shift");
  enter(writer, "??E", "Key Shift"); // 008
  enter(writer, "");
  enter(writer, "A");
  enter(writer, "", "Key Special");
  enter(writer, "Y");
  writer.run(kTapeFrames);
  enter(writer, "APPLE");
  writer.run(kTapeFrames);
  enter(writer, "", "Key Special");
  writer.run(kTapeFrames);
  const auto tape = writer.session().core().service<emu::MediaBay>()->written(writer.slot("tape2"), 0);
  REQUIRE(tape.has_value());

  const auto holds_apple = [](TestMachine& machine) {
    const std::vector<std::uint8_t> apple = {0x11, 0x25, 0x25, 0x27, 0x0B}; // in the keyboard's codes
    const auto ram = machine.memory(0x0C00, 0x0400);
    return !std::ranges::search(ram, apple).empty();
  };

  TestMachine reader("videobrain", kModel);
  reader.insert_file("cartridge", cartridge);
  reader.insert("tape", tape->image, "test." + tape->extension);
  reader.run(300);
  reader.press({"Play Tape"});
  enter(reader, "REVIEW");
  reader.run(kTapeFrames);
  CHECK_FALSE(holds_apple(reader));
  enter(reader, "PRINT ALL");
  reader.run(kTapeFrames);
  CHECK(holds_apple(reader));
}

TEST_CASE("VideoBrain replays (local)", "[videobrain]") {
  TestMachine machine("videobrain", kModel);
  machine.insert_file("cartridge", kCartridges / "tennis/tennis-en03.bin");
  machine.run(kStartFrames);
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    if (frame < 60) {
      return frame % 20 < 6 ? std::vector<std::string>{"Key Next"} : std::vector<std::string>{};
    }
    return frame % 60 < 30 ? std::vector<std::string>{"P1 Up"} : std::vector<std::string>{"P1 Down", "P1 Button"};
  });
}

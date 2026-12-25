// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Compucolor II: its ROM comes up, BASIC takes a line, disks are read and written, and states replay.

#include "cores/compucolor/disks.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/floppy/formats/ccvf/ccvf.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
namespace compucolor = cores::compucolor;

const std::filesystem::path kDisks = cores::testing::kLocalData / "usgames/compclr2_flop";
constexpr const char* kLast = "v879";
constexpr const char* kFirst = "v678";
constexpr int kStartFrames = 120;
constexpr std::uint16_t kScreen = 0x6000;

// The characters on the screen, the rows in the memory's order.
std::string screen(TestMachine& machine) {
  constexpr int kColumns = 64;
  constexpr int kRows = 32;
  std::string text;
  for (int at = 0; at < kColumns * kRows; ++at) {
    const char code = static_cast<char>(machine.peek(static_cast<std::uint16_t>(kScreen + at * 2)) & 0x7F);
    text += code >= ' ' ? code : ' ';
    if (at % kColumns == kColumns - 1) {
      text += '\n';
    }
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view words) { return screen(machine).find(words) != std::string::npos; }

void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"}, 4, 12);
    } else if (character == '"') {
      machine.press_shifted("Key Shift", "Key 2");
    } else if (character == '+') {
      machine.press_shifted("Key Shift", "Key ;");
    } else {
      machine.type(std::string_view(&character, 1));
    }
  }
}

// The machine starts in BASIC, which asks how much RAM it may use: Return is all there is.
void start_basic(TestMachine& machine) {
  machine.run(kStartFrames);
  machine.press({"Key Return"});
  machine.run(90);
}

// ESC and a letter picks what the machine does: E is BASIC as it was, D the disk system.
void choose(TestMachine& machine, const char* key) {
  machine.press({"Key Esc"});
  machine.press({key});
  machine.run(60);
}

} // namespace

TEST_CASE("Compucolor drive: stepping, reading and writing", "[compucolor]") {
  compucolor::Drive drive;
  drive.disk = std::make_shared<compucolor::Disk>();
  auto& levels = drive.disk->contents.levels;
  const auto nobody = [](bool, std::int64_t) {};
  constexpr std::int64_t kTurn = 399'360;

  SECTION("three windings, a step to a track") {
    for (const int windings : {2, 4, 1, 2}) {
      drive.select(true, false, windings, 0);
    }
    CHECK(drive.track() == 4);
    drive.select(true, false, 1, 0);
    CHECK(drive.track() == 3);
    drive.select(true, false, 7, 0);
    CHECK(drive.track() == 3);
    for (int step = 0; step < 300; ++step) {
      drive.select(true, false, 1 << ((step + 1) % 3), 0);
    }
    CHECK(drive.track() == 40);
  }
  SECTION("four windings, two steps to a track") {
    drive.set_four_phase(true);
    for (const int windings : {2, 4, 0, 1}) {
      drive.select(true, false, windings, 0);
    }
    CHECK(drive.track() == 2);
  }
  SECTION("what is written is read, a turn later") {
    drive.select(true, true, 1, 0);
    drive.set_level(true, 0);
    drive.set_level(false, 2600);
    drive.set_level(true, 2600 + 26 * 3);
    drive.run_to(5200, nobody);
    CHECK(drive.disk->written);
    drive.select(true, false, 1, 5200);
    std::vector<std::int64_t> changes;
    drive.run_to(kTurn + 5200, [&](bool, std::int64_t at) { changes.push_back(at); });
    REQUIRE(changes.size() == 2);
    CHECK(changes[1] - changes[0] == 26 * 3);
    CHECK(changes[0] >= kTurn + 2600);
    CHECK(changes[0] <= kTurn + 2600 + 26);
  }
  SECTION("a protected disk isn't written") {
    const auto before = levels;
    drive.disk->write_protected = true;
    drive.select(true, true, 1, 0);
    drive.set_level(false, 0);
    drive.run_to(kTurn, nobody);
    CHECK(levels == before);
    CHECK_FALSE(drive.disk->written);
  }
  SECTION("the motor stops after the drive is left") {
    drive.select(true, false, 1, 0);
    drive.select(false, false, 1, 0);
    CHECK(drive.motor_on());
    drive.run_to(1'400'000, nobody);
    CHECK_FALSE(drive.motor_on());
  }
}

TEST_CASE("Compucolor II starts (local)", "[compucolor]") {
  for (const char* const model : {kLast, kFirst}) {
    INFO(model);
    TestMachine machine("compucolor", model);
    machine.run(kStartFrames);
    INFO(screen(machine));
    CHECK(shows(machine, "MAXIMUM RAM AVAILABLE"));
    CHECK(shows(machine, model == std::string_view(kLast) ? "V8.79" : "V6.78"));
    CHECK(machine.lit_pixels() > 200);
    cores::testing::check_controls(machine);
  }
}

TEST_CASE("Compucolor II BASIC answers a line (local)", "[compucolor]") {
  for (const char* const model : {kLast, kFirst}) {
    INFO(model);
    TestMachine machine("compucolor", model);
    start_basic(machine);
    type(machine, "PRINT 12+34\n");
    machine.run(30);
    INFO(screen(machine));
    CHECK(shows(machine, "46"));
  }
}

TEST_CASE("Compucolor II replays (local)", "[compucolor]") {
  TestMachine machine("compucolor", kLast);
  machine.insert_file("disk1", kDisks / "invaders/invaders_epps.ccvf");
  start_basic(machine);
  machine.press({"Key Auto"});
  cores::testing::check_replay(machine, 300, [](int frame) {
    return frame % 40 < 10 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("Compucolor II reads a disk's directory (local)", "[compucolor]") {
  for (const char* const model : {kLast, kFirst}) {
    INFO(model);
    TestMachine machine("compucolor", model);
    machine.insert_file("disk1", kDisks / "invaders/invaders_epps.ccvf");
    start_basic(machine);
    choose(machine, "Key D");
    type(machine, "DIR\n");
    machine.run(60 * 8);
    INFO(screen(machine));
    CHECK(shows(machine, "DIRECTORY"));
    CHECK(shows(machine, "FREE SPACE"));
  }
}

TEST_CASE("Compucolor II writes a disk (local)", "[compucolor]") {
  TestMachine machine("compucolor", kLast);
  machine.insert_file("disk1", kDisks / "blank/blank.ccvf");
  start_basic(machine);
  choose(machine, "Key D");
  type(machine, "INI CD0:NEW 10\n");
  machine.run(60 * 30);
  type(machine, "DIR\n");
  machine.run(60 * 8);
  INFO(screen(machine));
  CHECK(shows(machine, "NEW"));
  CHECK(shows(machine, "FREE SPACE"));
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk1"), 0);
  REQUIRE(written.has_value());
  CHECK(devices::is_ccvf(written->image));
}

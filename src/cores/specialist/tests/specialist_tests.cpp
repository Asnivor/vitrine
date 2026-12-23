// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Specialist: every ROM set boots and answers its keyboard, tapes load through the monitor in real time and
// accelerated, recordings read back, the MX boots and writes its disks, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kCassettes = cores::testing::kLocalData / "specialist/cassettes";
const std::filesystem::path kDisks = cores::testing::kLocalData / "specialist/disks";

constexpr std::uint16_t kBlock = 0x1000;
constexpr std::size_t kBlockSize = 0x100;

// Brings a machine from its power-on to the prompt of its monitor.
void to_monitor(TestMachine& machine, const std::string& model) {
  machine.run(100);
  if (model == "specialist" || model == "lik") {
    machine.press({"Key F1"});
    machine.run(60);
    machine.press({"Key Enter"});
    machine.run(60);
  } else if (model == "specialist-mx") {
    machine.run(100);
    machine.press({"Key Enter"}); // the date
    machine.run(100);
    machine.press({"Key F7"}); // the debugger
    machine.run(100);
  }
}

// The disk's catalogue in RAMFOS, with the cursor on the last but one of its names.
void to_catalogue(TestMachine& machine) {
  machine.run(200);
  machine.press({"Key Enter"});
  machine.run(100);
  machine.press({"Key F6"});
  machine.run(300);
  machine.press({"Key Enter"});
  machine.run(60);
}

// A tape file: its addresses, bytes and checksum.
std::vector<std::uint8_t> tape_file(std::uint16_t load, std::size_t size) {
  const auto end = static_cast<std::uint16_t>(load + size - 1);
  std::vector<std::uint8_t> file = {static_cast<std::uint8_t>(load & 0xFF), static_cast<std::uint8_t>(load >> 8),
                                    static_cast<std::uint8_t>(end & 0xFF), static_cast<std::uint8_t>(end >> 8)};
  for (std::size_t index = 0; index < size; ++index) {
    file.push_back(static_cast<std::uint8_t>(index * 37 + (index >> 5)));
  }
  file.push_back(0);
  file.push_back(0);
  return file;
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

struct Boot {
  const char* model;
  const char* monitor;
  const char* fill;                // the monitor's command to fill &1000 to &10FF with &55
  std::size_t filled = kBlockSize; // the first monitor stops before the last address
};

} // namespace

TEST_CASE("Specialist ROM sets boot and their keyboards type (local)", "[specialist][local]") {
  const Boot boots[] = {{"specialist", "2", "F1000,10FF,55\n"},
                        {"specialist", "2-colour", "F1000,10FF,55\n"},
                        {"specialist", "2-romdisk", "F1000,10FF,55\n"},
                        {"specialist", "1", "F100010FF55\n", kBlockSize - 1},
                        {"specialist", "1-basic", "F100010FF55\n"},
                        {"lik", "lik", "F1000,10FF,55\n"},
                        {"lik", "lik2", "F1000,10FF,55\n"},
                        {"specialist-m", "m", "F1000,10FF,55\n"},
                        {"specialist-mx", "ramfos", "F1000,10FF,55\n"}};
  for (const Boot& boot : boots) {
    DYNAMIC_SECTION(boot.model << " " << boot.monitor) {
      TestMachine machine("specialist", boot.model, {{"monitor", std::string(boot.monitor)}});
      to_monitor(machine, boot.model);
      CHECK(machine.lit_pixels() > 100);
      machine.type(boot.fill);
      machine.run(60);
      CHECK(machine.memory(kBlock, boot.filled) == std::vector<std::uint8_t>(boot.filled, 0x55));
      CHECK(machine.peek(static_cast<std::uint16_t>(kBlock + boot.filled)) != 0x55);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Specialist MX BIOS 4.40 formats its RAM disk and starts NC (local)", "[specialist][local]") {
  for (const char* monitor : {"bios440", "nc"}) {
    DYNAMIC_SECTION(monitor) {
      TestMachine machine("specialist", "specialist-mx", {{"monitor", std::string(monitor)}});
      machine.run(230);
      const int prompt = machine.lit_pixels();
      machine.type("Y"); // FORMAT B: Y/N
      machine.run(300);
      CHECK(machine.lit_pixels() > prompt * 3); // the commander's two panels
    }
  }
}

TEST_CASE("Specialist picture timing (local)", "[specialist][local]") {
  TestMachine machine("specialist", "specialist");
  // 312 lines of 64 us
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(1e6 / (312 * 64)));
  const auto video = machine.session().core().video();
  CHECK(video.width == 417);
  CHECK(video.height == 288);
}

TEST_CASE("Specialist tapes load through the monitor, accelerated or not (local)", "[specialist][local]") {
  const std::size_t size = 700;
  const auto file = tape_file(kBlock, size);
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("specialist", "specialist", {{"accelerate", accelerate}});
    to_monitor(machine, "specialist");
    machine.insert("tape", file, "t.rks");
    machine.type("R\n");
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
    const int index = accelerate ? 1 : 0;
    frames[index] = machine.session().core().counters().frame - start;
    machine.run(60);
    loaded[index] = machine.memory(kBlock, size);
    CHECK(loaded[index] == std::vector<std::uint8_t>(file.begin() + 4, file.end() - 2));
  }
  CHECK(loaded[0] == loaded[1]);
  CHECK(frames[1] * 2 < frames[0]);
}

TEST_CASE("Specialist recordings read back (local)", "[specialist][local]") {
  TestMachine machine("specialist", "specialist");
  to_monitor(machine, "specialist");
  machine.type("F1000,10FF,55\n");
  machine.run(30);
  machine.type("W1000,10FF");
  machine.press({"Record Tape"}, 1, 0);
  machine.press({"Key Enter"});
  machine.run(400);
  machine.press({"Stop Tape"}, 1, 1);
  REQUIRE(machine.session().core().service<emu::TapeDeckStatus>()->loaded());
  machine.type("F1000,10FF,00\n");
  machine.run(30);
  REQUIRE(machine.peek(kBlock) == 0);
  machine.press({"Rewind Tape"}, 1, 1);
  machine.type("R\n");
  machine.press({"Play Tape"}, 1, 0);
  machine.run(500);
  CHECK(machine.memory(kBlock, kBlockSize) == std::vector<std::uint8_t>(kBlockSize, 0x55));
}

TEST_CASE("Specialist programs go straight into memory in colour (local)", "[specialist][local]") {
  for (const bool colour : {false, true}) {
    TestMachine machine("specialist", "specialist", {{"colour", std::string(colour ? "4" : "none")}});
    machine.insert_file("program", kCassettes / "mars2.rks");
    machine.run(400);
    machine.press({"Key Space"});
    machine.run(200);
    CHECK(machine.lit_pixels() > 2000);
    CHECK((colours_of(machine).size() > 2) == colour);
  }
}

TEST_CASE("Specialist MX disks boot, run a game and are written to (local)", "[specialist][local]") {
  TestMachine machine("specialist", "specialist-mx");
  machine.insert_file("disk1", kDisks / "bst_mx0.odi");
  to_catalogue(machine);
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const std::size_t slot = machine.slot("disk1");

  SECTION("a game from the disk") {
    for (int up = 0; up < 3; ++up) {
      machine.press({"Key Up"});
      machine.run(10);
    }
    machine.press({"Key Shift", "Key Enter"}); // Games
    machine.run(300);
    for (int up = 0; up < 2; ++up) {
      machine.press({"Key Up"});
      machine.run(10);
    }
    machine.press({"Key Shift", "Key Enter"}); // Gam0
    machine.run(300);
    machine.press({"Key Up"});
    machine.run(10);
    machine.press({"Key F6"}); // Mars
    machine.run(150);
    machine.press({"Key Enter"});
    machine.run(500);
    machine.press({"Key Space"});
    machine.run(300);
    CHECK(colours_of(machine).size() >= 6);
    CHECK_FALSE(bay->written(slot, 0).has_value());
  }
  SECTION("deleting a file writes the disk") {
    machine.press({"Key Up"});
    machine.run(10);
    machine.press({"Key Up"});
    machine.run(10);
    machine.press({"Key F2"}); // MX_DOS_4.EXE
    machine.run(100);
    machine.type("Y");
    machine.run(400);
    const auto written = bay->written(slot, 0);
    REQUIRE(written.has_value());
    const auto original = cores::testing::read_file(kDisks / "bst_mx0.odi");
    CHECK(written->image.size() == original.size());
    CHECK(written->image != original);
  }
}

TEST_CASE("Specialist states round-trip and replay (local)", "[specialist][local]") {
  for (const char* model : {"specialist", "lik", "specialist-m", "specialist-mx"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("specialist", model);
      cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
        const bool down = frame > 100 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}

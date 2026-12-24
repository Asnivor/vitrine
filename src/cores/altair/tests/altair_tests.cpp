// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Altair and the IMSAI: their monitors talk through the terminal, their systems start from disk, a program goes
// straight into memory, one is entered at the front panel's switches, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kAltair = cores::testing::kLocalData / "s100/altair";
const std::filesystem::path kImsai = cores::testing::kLocalData / "s100/imsai";

constexpr int kStartFrames = 80; // the terminal's own start, and the computer's after it

// The terminal's memory as text, in the order of its addresses.
std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kDisplaySize = 2048;
  constexpr std::uint8_t kLowBits = 0x7F;
  std::string text;
  for (std::uint16_t address = 0; address < kDisplaySize; ++address) {
    const auto character = static_cast<char>(machine.peek(address, "Terminal RAM") & kLowBits);
    text += character >= ' ' ? character : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"});
    } else {
      machine.type(std::string_view(&character, 1));
    }
  }
}

// Sets the front panel's switches, which start down.
void set_switches(TestMachine& machine, std::uint16_t from, std::uint16_t to) {
  for (int bit = 0; bit < 16; ++bit) {
    if ((((from ^ to) >> bit) & 1) != 0) {
      machine.press({"Switch " + std::to_string(bit)}, 1, 1);
    }
  }
}

} // namespace

TEST_CASE("Altair and IMSAI monitors answer on the terminal (local)", "[altair][local]") {
  SECTION("Altair 8800: Turnmon dumps memory") {
    TestMachine machine("altair", "altair8800");
    machine.run(kStartFrames);
    CHECK(shows(machine, "."));
    machine.press({"Key Caps Lock"}); // it knows capitals only
    type(machine, "M000100");
    CHECK(shows(machine, "M000100"));
    cores::testing::check_controls(machine);
  }
  SECTION("IMSAI 8080: it waits for the space bar, then prompts") {
    TestMachine machine("altair", "imsai8080");
    machine.run(kStartFrames);
    machine.press({"Key Space"});
    machine.run(60);
    CHECK(shows(machine, "IMSAI"));
    CHECK(shows(machine, "?"));
    cores::testing::check_controls(machine);
  }
}

TEST_CASE("Altair and IMSAI start their systems from disk (local)", "[altair][disk][local]") {
  struct System {
    const char* model;
    std::filesystem::path file;
    const char* says;
  };
  const std::vector<System> systems = {
      {"altair8800", kAltair / "disks/cpm22-56k.dsk", "CP/M"}, {"altair8800", kAltair / "disks/basic50.dsk", "MEMORY"},
      {"altair8800", kAltair / "disks/cpm14-24k.dsk", "CP/M"}, {"imsai8080", kImsai / "disks/cpm22.dsk", "CP/M"},
      {"imsai8080", kImsai / "disks/imdos202.dsk", "IMDOS"},
  };
  for (const System& system : systems) {
    DYNAMIC_SECTION(system.file.filename().string()) {
      TestMachine machine("altair", system.model);
      machine.insert_file("disk1", system.file);
      CHECK(machine.run_until([&] { return shows(machine, system.says); }, 1500));
      INFO(screen(machine));
      CHECK(machine.lit_pixels() > 20);
    }
  }
}

TEST_CASE("Altair CP/M lists its disk (local)", "[altair][disk][local]") {
  TestMachine machine("altair", "altair8800");
  machine.insert_file("disk1", kAltair / "disks/cpm22-56k.dsk");
  REQUIRE(machine.run_until([&] { return shows(machine, "A>"); }, 1500));
  type(machine, "DIR\n");
  CHECK(machine.run_until([&] { return shows(machine, "COM"); }, 600));
}

TEST_CASE("Altair BASIC goes straight into memory (local)", "[altair][program][local]") {
  TestMachine machine("altair", "altair8800");
  machine.insert_file("program", kAltair / "programs/basic4k32.hex");
  CHECK(machine.run_until([&] { return shows(machine, "MEMORY SIZE"); }, 300));
  type(machine, "\n");
  CHECK(machine.run_until([&] { return shows(machine, "TERMINAL WIDTH"); }, 200));
}

TEST_CASE("Altair: a program entered at the front panel runs (local)", "[altair][panel][local]") {
  TestMachine machine("altair", "altair8800", {{"start", std::string("panel")}});
  machine.run(kStartFrames);
  // IN &FF, STA &0080, JMP &0000
  std::uint16_t switches = 0;
  machine.press({"Panel Examine"}, 1, 1);
  const char* deposit = "Panel Deposit";
  for (const int byte : {0xDB, 0xFF, 0x32, 0x80, 0x00, 0xC3, 0x00, 0x00}) {
    set_switches(machine, switches, static_cast<std::uint16_t>(byte));
    switches = static_cast<std::uint16_t>(byte);
    machine.press({deposit}, 1, 1);
    deposit = "Panel Deposit Next";
  }
  CHECK(machine.peek(0) == 0xDB);
  CHECK(machine.peek(5) == 0xC3);
  CHECK(machine.peek(7) == 0x00);
  set_switches(machine, switches, 0);
  machine.press({"Panel Examine"}, 1, 1);
  machine.press({"Panel Run"}, 1, 1);
  set_switches(machine, 0, 0xA500);
  machine.run(2);
  CHECK(machine.peek(0x80) == 0xA5);
  machine.press({"Panel Stop"}, 1, 1);
  set_switches(machine, 0xA500, 0);
  machine.run(2);
  CHECK(machine.peek(0x80) == 0xA5); // it has stopped
}

TEST_CASE("Altair states round-trip and replay (local)", "[altair][local]") {
  const auto keys = [](int number) -> std::vector<std::string> {
    const bool down = number > 300 && (number / 6) % 3 == 0;
    return down ? std::vector<std::string>{(number / 18) % 2 == 0 ? "Key D" : "Key Return"}
                : std::vector<std::string>{};
  };
  SECTION("Altair 8800") {
    TestMachine machine("altair", "altair8800");
    machine.insert_file("disk1", kAltair / "disks/cpm22-56k.dsk");
    cores::testing::check_replay(machine, 500, keys);
  }
  SECTION("IMSAI 8080") {
    TestMachine machine("altair", "imsai8080");
    machine.insert_file("disk1", kImsai / "disks/cpm22.dsk");
    cores::testing::check_replay(machine, 500, keys);
  }
}

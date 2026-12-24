// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The H8 and the All-in-Ones: their monitors talk through the terminal, HDOS and CP/M start from hard-sectored disks
// and write to them, tapes load and record, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "heath8/disks";
const std::filesystem::path kTapes = cores::testing::kLocalData / "heath8/tapes";

constexpr int kBootFrames = 150;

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
    } else if (character == ':') {
      machine.press_shifted("Key Shift", "Key ;");
    } else if (character == '*') {
      machine.press_shifted("Key Shift", "Key 8");
    } else {
      machine.type(std::string_view(&character, 1));
    }
  }
}

// HDOS's loader finds the terminal's speed from spaces typed at it, then offers to start; CP/M says who it is at once.
bool starts(TestMachine& machine, std::string_view says) {
  for (int tries = 0; tries < 30 && !shows(machine, says) && !shows(machine, "<BOOT"); ++tries) {
    machine.run(50);
    if (says == "HDOS") {
      type(machine, " ");
    }
  }
  if (says == "HDOS") {
    machine.run(60);
    type(machine, "\n");
  }
  return machine.run_until([&] { return shows(machine, says); }, 900);
}

} // namespace

TEST_CASE("Heathkit monitors answer on the terminal (local)", "[heathkit][local]") {
  for (const char* model : {"h88", "h89"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("heathkit", model);
      machine.run(kBootFrames);
      CHECK(shows(machine, "H: "));
      CHECK(machine.lit_pixels() > 20);
      // the monitor's Substitute: an address, then what goes there
      type(machine, "S");
      CHECK(shows(machine, "ubstitute"));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Heathkit H89 starts its systems from disk (local)", "[heathkit][disk][local]") {
  struct System {
    const char* file;
    const char* says;
  };
  for (const System& system :
       {System{"hdos16.h8d", "HDOS"}, System{"hdos20.h8d", "HDOS"}, System{"cpm2203.h8d", "CP/M"}}) {
    DYNAMIC_SECTION(system.file) {
      TestMachine machine("heathkit", "h89");
      machine.insert_file("disk1", kDisks / system.file);
      machine.run(kBootFrames);
      type(machine, "B\n");
      CHECK(starts(machine, system.says));
    }
  }
}

TEST_CASE("Heathkit H8: the front panel looks into memory (local)", "[heathkit][panel][local]") {
  for (const char* monitor : {"pam8", "xcon8"}) {
    DYNAMIC_SECTION(monitor) {
      TestMachine machine("heathkit", "h8", {{"h8_monitor", std::string(monitor)}});
      machine.run(kBootFrames);
      CHECK(machine.lit_pixels() > 20);
      // memory 040 100 is &2040: change it to 123, octal
      const auto keys = [&](const std::vector<std::string>& list) {
        for (const std::string& key : list) {
          machine.press({key}, 8, 12);
        }
      };
      keys({"Panel Memory", "Panel 0", "Panel 4", "Panel 0", "Panel 1", "Panel 0", "Panel 0"});
      keys({"Panel Alter", "Panel 1", "Panel 2", "Panel 3"});
      CHECK(machine.peek(0x2040) == 0123);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Heathkit H8 starts its systems from disk (local)", "[heathkit][disk][local]") {
  struct System {
    const char* file;
    const char* says;
  };
  for (const System& system : {System{"hdos20.h8d", "HDOS"}, System{"cpm2203.h8d", "CP/M"}}) {
    DYNAMIC_SECTION(system.file) {
      TestMachine machine("heathkit", "h8");
      machine.insert_file("disk1", kDisks / system.file);
      machine.run(kBootFrames);
      machine.press({"Panel 1"}, 8, 4);
      CHECK(starts(machine, system.says));
    }
  }
}

TEST_CASE("Heathkit H88 loads a tape (local)", "[heathkit][tape][local]") {
  TestMachine machine("heathkit", "h88", {{"ram", std::string("48")}});
  machine.insert_file("tape", kTapes / "exbasic.h8t");
  machine.run(kBootFrames);
  type(machine, "L\n");
  machine.press({"Play Tape"}, 1, 1);
  // the first record's data goes to 2040, which begins with a jump
  CHECK(machine.run_until([&] { return machine.peek(0x2040) == 0xC3; }, 3000));
}

TEST_CASE("Heathkit picture and speed", "[heathkit][local]") {
  TestMachine machine("heathkit", "h89");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.98).margin(0.02));
  TestMachine european("heathkit", "h89", {{"field_rate", std::string("50")}});
  CHECK(european.session().core().refresh_rate().to_double() == Catch::Approx(49.95).margin(0.02));
}

TEST_CASE("Heathkit H8 states round-trip and replay (local)", "[heathkit][local]") {
  TestMachine machine("heathkit", "h8", {{"auto_boot", true}});
  machine.insert_file("disk1", kDisks / "hdos20.h8d");
  cores::testing::check_replay(machine, 500, [](int number) -> std::vector<std::string> {
    const bool down = number > 300 && (number / 10) % 3 == 0;
    return down ? std::vector<std::string>{(number / 30) % 2 == 0 ? "Panel Memory" : "Key Return"}
                : std::vector<std::string>{};
  });
}

TEST_CASE("Heathkit states round-trip and replay (local)", "[heathkit][local]") {
  TestMachine machine("heathkit", "h89");
  machine.insert_file("disk1", kDisks / "hdos20.h8d");
  machine.run(kBootFrames);
  type(machine, "B\n");
  cores::testing::check_replay(machine, 500, [](int number) -> std::vector<std::string> {
    const bool down = number > 300 && (number / 6) % 3 == 0;
    return down ? std::vector<std::string>{(number / 18) % 2 == 0 ? "Key D" : "Key Return"}
                : std::vector<std::string>{};
  });
}

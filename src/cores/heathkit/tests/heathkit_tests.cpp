// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The All-in-Ones: their monitors talk through the terminal, HDOS and CP/M start from hard-sectored disks and write to
// them, tapes load and record, and states replay.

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
      CHECK(machine.run_until([&] { return shows(machine, system.says); }, 1500));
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

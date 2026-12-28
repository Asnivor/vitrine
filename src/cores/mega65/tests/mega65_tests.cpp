// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MEGA65 with the Open ROMs: both video standards start BASIC and answer the keyboard, and a state replays.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kStartFrames = 300;
constexpr std::uint16_t kSpare = 0xC000;  // memory that BASIC leaves alone

// The C64's keys by name.
void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    const std::string key = character == ' '    ? "Space"
                            : character == '\n' ? "Return"
                            : character == ','  ? "Comma"
                                                : std::string(1, character);
    machine.press({"Key " + key}, 4, 4);
  }
}

// Whether `text` is in the first 128K, in screen codes: wherever the ROM keeps its screen (the Open ROMs: in bank 1).
[[nodiscard]] bool shows(TestMachine& machine, std::string_view text) {
  std::vector<std::uint8_t> codes(text.size());
  std::ranges::transform(text, codes.begin(), [](char c) { return static_cast<std::uint8_t>(c >= 'A' ? c - '@' : c); });
  auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("Chip RAM");
  REQUIRE(ram != nullptr);
  std::vector<std::uint8_t> low(0x20000);
  for (std::size_t address = 0; address < low.size(); ++address) {
    low[address] = ram->peek(address);
  }
  return !std::ranges::search(low, codes).empty();
}

} // namespace

TEST_CASE("MEGA65 starts the Open ROMs' BASIC, which answers (local)", "[mega65][local]") {
  for (const char* model : {"Mega65Pal", "Mega65Ntsc"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("mega65", model);
      const bool pal = std::string_view(model) == "Mega65Pal";
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(pal ? 50.08 : 59.83).margin(0.01));
      machine.run(kStartFrames);
      CHECK(shows(machine, "READY."));
      type(machine, "POKE 49152,42\n");
      CHECK(machine.peek(kSpare) == 42);
      CHECK(machine.lit_pixels() > 1000);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("MEGA65 replays from a state (local)", "[mega65][local]") {
  TestMachine machine("mega65", "Mega65Pal");
  cores::testing::check_replay(machine, 240, [](int frame) {
    return frame >= 200 && frame < 204 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("MEGA65 with its own ROM: BASIC 65 takes its keys in PETSCII and reads the clock (local)",
          "[mega65][local]") {
  TestMachine machine("mega65", "", {{"rom", "920413"}, {"clock", "2024-02-29 23:59:58"}});
  machine.run(150);
  CHECK(shows(machine, "READY."));
  type(machine, "POKE 6144,42\n");
  CHECK(machine.peek(0x1800) == 42); // which BASIC 65 leaves for programs

  // the title has the clock's date and time
  CHECK(shows(machine, "29-FEB-2024 23:59:5"));
  machine.run(60); // into the next month
  machine.press({"Reset"}, 4, 150);
  CHECK(shows(machine, "01-MAR-2024 00:00:0"));
}

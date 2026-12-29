// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HP 150: MS-DOS from a floppy and from a hard disk, Windows, the touch screen, a file written and read back, and
// replay. With HP's ROMs and disks, which stay local.

#include "cores/shared/tests/test_machine.h"
#include "emu/services.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kFiles = cores::testing::kLocalData / "hp150";

// The characters' memory, in which each row stands as it is shown; every other byte is how it looks.
std::string text(TestMachine& machine) {
  constexpr int kBytes = 0x3000;
  std::string out;
  for (int at = 0; at < kBytes; at += 2) {
    const std::uint8_t code = machine.peek(static_cast<std::uint16_t>(at), "Display RAM");
    out += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
  }
  return out;
}
bool wait_for(TestMachine& machine, std::string_view wanted, int seconds = 60) {
  for (int step = 0; step < seconds * 6; ++step) {
    if (text(machine).find(wanted) != std::string::npos) {
      return true;
    }
    machine.run(10);
  }
  return false;
}
int count(const std::string& in, std::string_view wanted) {
  int found = 0;
  for (std::size_t at = in.find(wanted); at != std::string::npos; at = in.find(wanted, at + 1)) {
    ++found;
  }
  return found;
}

void type(TestMachine& machine, std::string_view line) {
  for (const char character : line) {
    switch (character) {
    case '\n':
      machine.press({"Key Return"}, 3, 3);
      break;
    case ' ':
      machine.press({"Key Space"}, 3, 3);
      break;
    case '>':
      machine.press_shifted("Key Left Shift", "Key .", 3, 4);
      break;
    case ':':
      machine.press_shifted("Key Left Shift", "Key ;", 3, 4);
      break;
    default:
      machine.press({std::string("Key ") +
                     (character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character)},
                    3, 3);
      break;
    }
  }
}

// A finger at a point of the picture, which is 1536 by 390.
void touch(TestMachine& machine, int x, int y) {
  host::Session& session = machine.session();
  auto input = session.make_input();
  const auto& controller = session.controller();
  const auto finger = controller.find_button("Touch");
  const auto across = controller.find_axis("Touch X");
  const auto down = controller.find_axis("Touch Y");
  REQUIRE((finger && across && down));
  input.set_pressed(*finger, true);
  input.set_axis(*across, x);
  input.set_axis(*down, y);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input);
  }
}

// A 9133XV with MS-DOS 3.20 on it, at its prompt.
void start_hard_disk(TestMachine& machine, const char* disk) {
  machine.insert_file("harddisk", kFiles / disk);
  REQUIRE(wait_for(machine, "A:\\ >"));
  machine.run(60);
}

} // namespace

TEST_CASE("HP 150: with no disk it says that nothing could be loaded (local)", "[hp150][local]") {
  for (const char* model : {"hp150", "hp150ii"}) {
    INFO(model);
    TestMachine machine("hp150", "", {{"model", model}, {"ram", "256"}});
    CHECK(wait_for(machine, "Load Op Sys"));
  }
}

TEST_CASE("HP 150: MS-DOS 2.11 and its menu from a floppy disk, and a finger on the menu (local)", "[hp150][local]") {
  TestMachine machine("hp150", "", {{"ram", "256"}});
  machine.insert_file("disk1", kFiles / "disks/SYSLATM1.IMD");
  REQUIRE(wait_for(machine, "Comenzar")); // the Personal Applications Manager, in Spanish
  machine.run(120);
  CHECK(text(machine).find("BLOCK") == std::string::npos);
  cores::testing::check_replay(machine, 240, [](int frame) {
    return frame % 40 < 4 ? std::vector<std::string>{frame % 80 < 40 ? "Key Right" : "Touch"}
                          : std::vector<std::string>{};
  });
  touch(machine, 1100, 345);             // "Terminal", the sixth of the labels below
  CHECK(wait_for(machine, "BLOCK", 10)); // the terminal's own labels, from the ROM
}

TEST_CASE("HP 150: MS-DOS 3.20 from the hard disk, and a file (local)", "[hp150][local]") {
  TestMachine machine("hp150", "", {{"drives", "9133xv"}});
  start_hard_disk(machine, "hp150_dos32_fresh.hpi");
  type(machine, "echo our own words >test.txt\n");
  machine.run(120);
  CHECK(count(text(machine), "our own words") == 1); // as typed
  type(machine, "type test.txt\n");
  machine.run(120);
  CHECK(count(text(machine), "our own words") == 2);
  const auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(bay->written(machine.slot("harddisk"), 0).has_value());
}

TEST_CASE("HP 150: Windows 1.03 draws over the whole screen (local)", "[hp150][local]") {
  TestMachine machine("hp150", "", {{"drives", "9133xv"}, {"ram", "640"}});
  start_hard_disk(machine, "hp150_dos32_winapps.hpi");
  type(machine, "win\n");
  constexpr std::size_t kMostOfIt = 300'000; // of the 599,040 points
  CHECK(machine.run_until([&] { return machine.lit_pixels() > kMostOfIt; }, 2400));
}

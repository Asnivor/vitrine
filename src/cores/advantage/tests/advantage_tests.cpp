// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The North Star Advantage: its CP/M, BASIC and graphics DOS start from their disks, North Star's own diagnostics pass
// (keyboard and disks), a file is written, and states replay. With the real PROMs and disks, which stay local.

#include "cores/advantage/keyboard.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "advantage/disks";

constexpr int kColumns = 80;
constexpr int kLinesPerRow = 10;
constexpr int kGlyphLines = 7;
constexpr std::uint16_t kFontOfL = 0x0695; // in PROM revision B

// The PROM's characters from '!' to '~'.
std::vector<std::uint8_t> font_of(TestMachine& machine) {
  std::vector<std::uint8_t> font;
  for (int at = kFontOfL + ('!' - 'L') * kGlyphLines; at < kFontOfL + ('~' + 1 - 'L') * kGlyphLines; ++at) {
    font.push_back(machine.peek(static_cast<std::uint16_t>(at), "ROM"));
  }
  return font;
}

// The screen's text: it is drawn as dots, so each place is looked up in the PROM's characters.
std::string screen(TestMachine& machine) {
  const auto video = machine.session().core().video();
  static const std::vector<std::uint8_t> kFont = font_of(machine);
  std::string text;
  for (int row = 0; row < 240 / kLinesPerRow; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      std::array<std::uint8_t, kLinesPerRow> cell{};
      for (int line = 0; line < kLinesPerRow; ++line) {
        const std::uint32_t* at =
            video.pixels + static_cast<std::ptrdiff_t>(row * kLinesPerRow + line) * video.pitch + column * 8;
        int dots = 0;
        for (int dot = 0; dot < 8; ++dot) {
          dots = dots << 1 | ((at[dot] & 0xFFFFFFU) != 0 ? 1 : 0);
        }
        cell[static_cast<std::size_t>(line)] = static_cast<std::uint8_t>(dots);
      }
      char found = ' ';
      for (char wanted = '!'; wanted <= '~' && found == ' '; ++wanted) {
        const std::uint8_t* glyph = kFont.data() + static_cast<std::ptrdiff_t>(wanted - '!') * kGlyphLines;
        for (int top = 0; top <= kLinesPerRow - kGlyphLines && found == ' '; ++top) {
          bool same = true;
          for (int line = 0; line < kLinesPerRow && same; ++line) {
            const bool inside = line >= top && line < top + kGlyphLines;
            same = cell[static_cast<std::size_t>(line)] == (inside ? glyph[line - top] : 0);
          }
          if (same) {
            found = wanted;
          }
        }
      }
      text += found;
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == ':') {
      machine.press_shifted("Key Left Shift", "Key ;", 4, 6);
      continue;
    }
    machine.press({character == '\n'  ? std::string("Key Return")
                   : character == ' ' ? std::string("Key Space")
                                      : std::string("Key ") + character},
                  4, 6);
  }
}

// The PROM first tries the drive by itself, for software of another kind; Return then starts drive 1.
void start(TestMachine& machine, const char* disk) {
  machine.insert_file("disk1", kDisks / (std::string(disk) + ".nsi"));
  machine.run(300);
  REQUIRE(machine.run_until([&] { return shows(machine, "LOAD SYSTEM"); }, 600));
  machine.press({"Key Return"});
}

bool wait_for(TestMachine& machine, std::string_view text, int seconds = 30) {
  for (int step = 0; step < seconds * 6; ++step) {
    if (shows(machine, text)) {
      return true;
    }
    machine.run(10);
  }
  return false;
}

} // namespace

TEST_CASE("Advantage: both PROMs pass their tests and ask for a system (local)", "[advantage][local]") {
  for (const char* rom : {"a", "b"}) {
    INFO(rom);
    TestMachine machine("advantage", "", {{"rom", rom}});
    machine.run(700);
    CHECK(machine.lit_pixels() > 100); // "LOAD SYSTEM" and the cursor
    CHECK(machine.lit_pixels() < 1000);
  }
}

TEST_CASE("Advantage: each system starts from its disk (local)", "[advantage][local]") {
  constexpr std::pair<const char*, const char*> kSystems[] = {
      {"cpmbasic", "A>"},
      {"wordstar", "A>"},
      {"nscs58", "A>"},
      {"gdos210", "READY"},
      {"dosgbasi", "Version 2.0.0"},
      {"demodiag", "SELECT ACTIVITY>"},
  };
  for (const auto& [disk, wanted] : kSystems) {
    INFO(disk);
    TestMachine machine("advantage", "");
    start(machine, disk);
    CHECK(wait_for(machine, wanted));
  }
}

TEST_CASE("Advantage: CP/M lists its disk and copies a file to the second drive (local)", "[advantage][local]") {
  std::vector<std::uint8_t> written;
  {
    TestMachine machine("advantage", "");
    machine.insert_file("disk2", kDisks / "nscs61.nsi");
    start(machine, "cpmbasic");
    REQUIRE(wait_for(machine, "A>"));
    type(machine, "DIR\n");
    CHECK(wait_for(machine, "BLACKBOX BAS"));
    machine.run(60);
    type(machine, "PIP B:=GO.COM\n");
    machine.run(600);
    const auto after = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk2"), 0);
    INFO(screen(machine));
    REQUIRE(after.has_value());
    CHECK(after->extension == "nsi");
    written = after->image;
  }
  TestMachine machine("advantage", "");
  machine.insert("disk2", written, "written.nsi");
  start(machine, "cpmbasic");
  REQUIRE(wait_for(machine, "A>"));
  type(machine, "DIR B:GO.COM\n");
  CHECK(wait_for(machine, "B: GO "));
}

TEST_CASE("Advantage: North Star's disk test passes in both drives (local)", "[advantage][local]") {
  TestMachine machine("advantage", "");
  start(machine, "demodiag");
  REQUIRE(wait_for(machine, "SELECT ACTIVITY>"));
  type(machine, "3");
  machine.run(1000);
  type(machine, "2");
  machine.run(300);
  type(machine, "1");
  machine.run(500);
  for (const char* drive : {"disk1", "disk2"}) {
    machine.insert_file(drive, kDisks / "nscs10.nsi");
  }
  type(machine, "\n");
  machine.run(4800);
  const std::string report = screen(machine);
  INFO(report);
  const std::size_t first = report.find("Status:PASSING");
  REQUIRE(first != std::string::npos);
  CHECK(report.find("Status:PASSING", first + 1) != std::string::npos);
}

TEST_CASE("Advantage: North Star's keyboard test accepts every key (local)", "[advantage][local]") {
  TestMachine machine("advantage", "");
  start(machine, "demodiag");
  REQUIRE(wait_for(machine, "SELECT ACTIVITY>"));
  type(machine, "3");
  machine.run(1000);
  type(machine, "2");
  machine.run(300);
  type(machine, "4");
  REQUIRE(wait_for(machine, "character to continue", 60));
  machine.run(120);
  machine.press({"Key Space"});
  machine.run(400);
  machine.press({"Key Space"});
  const bool ready = wait_for(machine, "1st Row", 10);
  INFO(screen(machine));
  REQUIRE(ready);
  machine.run(120);
  auto rows = cores::advantage::keyboard_rows();
  std::ranges::reverse(rows.back().keys); // ENTER is asked for before the space bar
  // Every key with others held down, in the order the test asks for them.
  const auto press_rows = [&](const std::vector<std::string>& held, std::size_t first, std::size_t last) {
    for (std::size_t row = first; row <= last; ++row) {
      for (const auto& key : rows[row].keys) {
        const std::string name(key.control);
        if (name.ends_with("Lock") || name.ends_with("Shift") || name.ends_with("Caps") || name == "Key Cmnd" ||
            name == "Key Control" || (row == 2 && name == "Key Return")) {
          continue; // they give no code by themselves, or are drawn over two rows
        }
        auto input = machine.session().make_input();
        const auto hold = [&](const std::string& control, int frames) {
          input.set_pressed(*machine.session().controller().find_button(control), true);
          for (int frame = 0; frame < frames; ++frame) {
            machine.session().run_frame(input);
          }
        };
        for (const std::string& control : held) {
          hold(control, 2);
        }
        hold(name, 4);
        machine.run(6);
      }
      machine.run(60);
    }
    machine.run(200);
  };
  const std::vector<std::vector<std::string>> kCases = {
      {}, {"Key Left Shift"}, {"Key Control"}, {"Key Left Shift", "Key Control"}, {"Key Cmnd"}};
  for (const auto& held : kCases) {
    press_rows(held, 0, rows.size() - 1);
    INFO(screen(machine));
    CHECK(shows(machine, "This case was"));
    CHECK_FALSE(shows(machine, "errors detected"));
  }
  for (const char* key : {"Key Y", "Key All Caps", "Key Y"}) {
    machine.press({key}, 4, 200);
  }
  press_rows({}, 1, 2);
  CHECK(shows(machine, "This case was"));
  CHECK_FALSE(shows(machine, "errors detected"));
  for (const char* key : {"Key All Caps", "Key Y", "Key Cursor Lock", "Key Y", "Key Pad 1", "Key Pad 2", "Key Pad 3",
                          "Key Pad 0", "Key Pad ."}) {
    machine.press({key}, 4, 200);
  }
  INFO(screen(machine));
  CHECK_FALSE(shows(machine, "errors detected"));
  CHECK_FALSE(shows(machine, "?"));
}

TEST_CASE("Advantage: a state taken while a disk is read replays (local)", "[advantage][local]") {
  TestMachine machine("advantage", "");
  start(machine, "gdos210");
  machine.run(60);
  cores::testing::check_replay(machine, 300, [](int) { return std::vector<std::string>{}; });
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Luxor ABC 1600 with its own ROMs: the boot ROM's prompt, drawn by the mover from the font that the ROM keeps
// beside the picture, what it answers to the ABC 99's keys, and a run that replays from a state.

#include "cores/shared/tests/test_machine.h"
#include "emu/services.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::check_replay;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = kLocalData / "m68kbox/abc1600-disks";

// The boot ROM's console: characters of 9 by 14 dots from (10, 10), copied by the mover from a font of 96 that the ROM
// has written into the video memory right of the 768 dots that are shown. A line of the memory is 128 bytes.
constexpr int kLineBytes = 128;
constexpr int kFontX = 0x300;
constexpr int kFontY = 0x20;
constexpr int kCellWidth = 9;
constexpr int kCellHeight = 14;
constexpr int kLeft = 10;
constexpr int kTop = 10;
constexpr int kColumns = 82;
constexpr int kRows = 70;
constexpr int kGlyphs = 96;

using Cell = std::array<std::uint16_t, kCellHeight>;

Cell cell(emu::MemoryDomain& memory, int x, int y) {
  Cell rows{};
  for (int line = 0; line < kCellHeight; ++line) {
    const auto place = static_cast<std::uint64_t>((y + line) * kLineBytes + x / 8);
    const std::uint32_t bits = (static_cast<std::uint32_t>(memory.peek(place)) << 16) |
                               (static_cast<std::uint32_t>(memory.peek(place + 1)) << 8) | memory.peek(place + 2);
    rows[static_cast<std::size_t>(line)] = static_cast<std::uint16_t>((bits >> (24 - kCellWidth - x % 8)) & 0x1FF);
  }
  return rows;
}

// The text of the picture: a cell that is no character of the font reads as '#' (the cursor is a block).
std::string screen(TestMachine& machine) {
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("Video RAM");
  REQUIRE(memory != nullptr);
  std::map<Cell, char> font;
  for (int glyph = kGlyphs - 1; glyph >= 0; --glyph) {
    font[cell(*memory, kFontX + (glyph % 16) * kCellWidth, kFontY + (glyph / 16) * kCellHeight)] =
        static_cast<char>(' ' + glyph);
  }
  std::string text;
  for (int row = 0; row < kRows; ++row) {
    std::string line;
    for (int column = 0; column < kColumns; ++column) {
      const auto found = font.find(cell(*memory, kLeft + column * kCellWidth, kTop + row * kCellHeight));
      line += found != font.end() ? found->second : '#';
    }
    line.erase(line.find_last_not_of(' ') + 1);
    if (!line.empty()) {
      text += line + '\n';
    }
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view words) { return screen(machine).find(words) != std::string::npos; }

// Runs until the screen shows the words, looking every few frames.
bool waits_for(TestMachine& machine, std::string_view words, int frames) {
  constexpr int kLook = 10;
  for (int frame = 0; frame < frames; frame += kLook) {
    machine.run(kLook);
    if (shows(machine, words)) {
      return true;
    }
  }
  return false;
}

// Types and waits until the screen shows the words.
bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "abc1600");
  typist.type(script);
  for (int frame = 0; frame < static_cast<int>(script.size()) * 12 + 20; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  return waits_for(machine, words, frames);
}

} // namespace

TEST_CASE("ABC 1600: the boot ROM writes its name with the mover (local)", "[abc1600][local]") {
  TestMachine machine("abc1600", "abc1600");
  check_controls(machine);
  const bool named = waits_for(machine, "M68000 prom", 900);
  INFO(screen(machine));
  REQUIRE(named);
  CHECK(machine.lit_pixels() > 200);
}

TEST_CASE("ABC 1600: the boot ROM hears the ABC 99's keys (local)", "[abc1600][local]") {
  TestMachine machine("abc1600", "abc1600");
  REQUIRE(waits_for(machine, "M68000 prom", 900));
  const bool answered = answers(machine, "hello(1,2)\n", "Bad command", 300);
  INFO(screen(machine));
  CHECK(shows(machine, "hello(1,2)"));
  CHECK(answered);
}

TEST_CASE("ABC 1600: the boot ROM starts a floppy disk, whose loader asks for the root device (local)",
          "[abc1600][local]") {
  TestMachine machine("abc1600", "abc1600");
  machine.insert_file("disk1", kDisks / "systest/mount1600_systest1600_bootpar.img");
  REQUIRE(waits_for(machine, "M68000 prom", 900));
  const bool loaded = answers(machine, "mf(2,0)\n", "Root device \"xx(nn,nn)\" ?", 3600);
  INFO(screen(machine));
  CHECK(loaded);
  CHECK(shows(machine, "System Boot"));
  CHECK(!shows(machine, "mf:"));
}

// Luxor's Unix from its installation floppy to a shell, which makes a file on it. The floppy is nearly full, so the
// file stays empty ("No space"), but its name is written.
TEST_CASE("ABC 1600: ABCenix starts from its floppy and its shell writes to it (local)", "[abc1600][local]") {
  TestMachine machine("abc1600", "abc1600");
  machine.insert_file("disk1", kDisks / "abcenix/mount.td0");
  REQUIRE(waits_for(machine, "M68000 prom", 900));
  REQUIRE(answers(machine, "mf(2,0)\n", "Root device \"xx(nn,nn)\" ?", 3600));
  REQUIRE(answers(machine, "mf(2,0)\n", "\n>", 1200));
  const bool started = answers(machine, "abcenix\n", "4.0M\n# ", 9000);
  INFO(screen(machine));
  REQUIRE(started);
  CHECK(shows(machine, "ABCenix Ver. 5.12"));
  CHECK(answers(machine, "echo Hello from ABCenix\n", "\nHello from ABCenix", 600)); // capitals stay capitals
  CHECK(answers(machine, "echo x >/tmp/Vitrine\n", "No space on dev 9,2", 3000));
  machine.run(300);
  const bool listed = answers(machine, "echo /tmp/*\n", "\n/tmp/Vitrine", 2400);
  UNSCOPED_INFO(screen(machine));
  CHECK(listed);
  machine.run(2400); // the system writes its buffers back now and then
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk1"), 0);
  REQUIRE(written.has_value());
  const std::string image(written->image.begin(), written->image.end());
  CHECK(image.find(std::string("Vitrine\0", 8)) != std::string::npos);
}

// How the machine starts is in its EEPROM: 32 bytes that must add up to 1, carries added in, for the ROM and the loader
// to believe them.
TEST_CASE("ABC 1600: the EEPROM holds how it starts, and is kept (local)", "[abc1600][local]") {
  const auto sum = [](const std::vector<std::uint8_t>& bytes) {
    unsigned total = 0;
    for (const auto byte : bytes) {
      total += byte;
    }
    while (total > 0xFF) {
      total = (total & 0xFF) + (total >> 8);
    }
    return total;
  };
  TestMachine asks("abc1600", "abc1600");
  auto* kept = asks.session().core().service<emu::SaveRam>();
  REQUIRE(kept != nullptr);
  auto bytes = kept->save_ram();
  REQUIRE(bytes.size() == 32);
  CHECK(bytes[0] == 'd');
  CHECK(bytes[3] == 0);
  CHECK(sum(bytes) == 1);

  TestMachine starts("abc1600", "abc1600", {{"start", std::string("hard_disk")}});
  auto* other = starts.session().core().service<emu::SaveRam>();
  bytes[20] = 0x55; // something that a program has kept there
  other->load_save_ram(bytes);
  bytes = other->save_ram();
  CHECK(bytes[20] == 0x55);
  CHECK(bytes[3] == 3); // the setting's, whatever was kept
  CHECK(sum(bytes) == 1);
}

// A Unix's signs, which a Swedish keyboard has under its own letters; the ROM's font shows them as the signs.
TEST_CASE("ABC 1600: the signs under the Swedish letters are typed (local)", "[abc1600][local]") {
  TestMachine machine("abc1600", "abc1600");
  REQUIRE(waits_for(machine, "M68000 prom", 900));
  const bool typed = answers(machine, "a$[]|\\Bc@d", "a$[]|\\Bc@\nd", 300); // "@" gives the line up, as it did then
  INFO(screen(machine));
  CHECK(typed);
}

// The hard disk that Luxor's programs made (docs/abc1600.md): the machine starts it by itself, asks who is there, and
// the user "demo" has the window system, whose pointer the mouse moves.
TEST_CASE("ABC 1600: ABCenix starts from the hard disk to its windows and the mouse (local)", "[abc1600][local]") {
  TestMachine machine("abc1600", "abc1600", {{"start", std::string("hard_disk")}});
  machine.insert_file("hard_disk", kDisks / "abcenix518_installed.img");
  const bool asked = waits_for(machine, "login:", 16000);
  INFO(screen(machine));
  REQUIRE(asked);
  CHECK(shows(machine, "ABC 1600 Window version"));
  CHECK(shows(machine, "Jan 01")); // the clock chip's date
  const int text = machine.lit_pixels();
  answers(machine, "demo\n", "no such words", 5500);
  CHECK(machine.lit_pixels() > 20 * text); // the desktop's grey

  auto& session = machine.session();
  const auto pull = [&](int frames, int across, int down) {
    for (int frame = 0; frame < frames; ++frame) {
      auto input = session.make_input();
      input.set_axis(session.controller().find_axis("Mouse X").value(), across);
      input.set_axis(session.controller().find_axis("Mouse Y").value(), down);
      session.run_frame(input);
    }
    machine.run(30);
  };
  const auto before = machine.picture();
  pull(20, 4, 4);
  const int moved = machine.rows_changed(before);
  CHECK(moved > 35); // the pointer, gone here and come there
  CHECK(moved < 120);
  pull(20, -4, -4);
  CHECK(machine.rows_changed(before) < 30); // back, but for a dot that is lost in halving the steps
}

TEST_CASE("ABC 1600: the picture lies on its side when the monitor does (local)", "[abc1600][local]") {
  TestMachine machine("abc1600", "abc1600", {{"monitor", std::string("landscape")}});
  machine.run(600);
  const auto view = machine.session().core().video();
  CHECK(view.width == 1024);
  CHECK(view.height == 768);
  CHECK(machine.lit_pixels() > 200);
}

TEST_CASE("ABC 1600: a run is deterministic and a state halfway replays it (local)", "[abc1600][local]") {
  TestMachine machine("abc1600", "abc1600");
  check_replay(machine, 400, [](int frame) {
    return frame >= 300 && frame < 304 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

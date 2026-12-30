// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const std::filesystem::path kDisks = kLocalData / "pcrel/mbc55x";
constexpr int kFramesToDos = 1050; // the motors' wait and DOS itself, until it asks for the date

// Types a script and gives what was printed meanwhile. The screen is only dots, so what DOS says is read there.
std::string print(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "mbc55x");
  typist.type(script);
  std::string printed;
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
    const auto bytes = session.core().service<emu::Printer>()->printed();
    std::ranges::copy_if(bytes, std::back_inserter(printed), [](std::uint8_t byte) { return byte < 0x7F; });
  }
  return printed;
}

std::string at_dos(TestMachine& machine, std::string_view commands, int frames) {
  machine.run(kFramesToDos);
  return print(machine, "\n~80\n~120" + std::string(commands), frames + 250);
}

bool holds(const std::string& text, std::string_view words) { return text.find(words) != std::string::npos; }

int colours(TestMachine& machine) {
  auto picture = machine.picture();
  std::ranges::sort(picture);
  return static_cast<int>(std::ranges::distance(picture.begin(), std::ranges::unique(picture).begin()));
}

} // namespace

TEST_CASE("MBC-55x: MS-DOS starts and prints a directory", "[mbc55x][local]") {
  TestMachine machine("mbc55x", "mbc555-2");
  machine.insert_file("drive_a", kDisks / "msdos2111.ima");
  const std::string printed = at_dos(machine, "{Ctrl+P}dir\n", 700);
  INFO(printed);
  CHECK(holds(printed, "Volume in drive A is SANYO_SYS"));
  CHECK(holds(printed, "BASIC    EXE    46976"));
  CHECK(holds(printed, "197632 bytes free"));
  check_controls(machine);
}

TEST_CASE("MBC-55x: every size of memory is found", "[mbc55x][local]") {
  const auto total = [](const char* size) {
    TestMachine machine("mbc55x", "mbc555-2", {{"memory", std::string(size)}});
    machine.insert_file("drive_a", kDisks / "msdos2111.ima");
    return at_dos(machine, "{Ctrl+P}chkdsk\n", 900);
  };
  // The green part of the picture is the last 16K.
  const auto small = total("128"); // outside the check, which can't skip
  CHECK(holds(small, "114176 bytes total memory"));
  CHECK(holds(total("192"), "179712 bytes total memory"));
  CHECK(holds(total("256"), "245248 bytes total memory"));
}

// Formats a disk in drive B and puts a program on it.
std::vector<std::uint8_t> written_disk() {
  TestMachine machine("mbc55x", "mbc555-2");
  machine.insert_file("drive_a", kDisks / "msdos2111.ima");
  machine.insert("drive_b", std::vector<std::uint8_t>(368640), "blank.img");
  const std::string printed =
      at_dos(machine, "{Ctrl+P}format b:\n~700{Key Space}~3000n\n~100copy debug.com b:\n~400", 4700);
  CHECK(holds(printed, "362496 bytes available on disk"));
  CHECK(holds(printed, "1 File(s) copied"));
  machine.run(200); // the motors stop
  const auto disk = machine.session().core().service<emu::MediaBay>()->written(machine.slot("drive_b"), 0);
  REQUIRE(disk.has_value());
  return disk->image;
}

TEST_CASE("MBC-55x: a disk is formatted and written, and another machine reads it", "[mbc55x][local]") {
  const auto written = written_disk();
  TestMachine machine("mbc55x", "mbc555-2");
  machine.insert_file("drive_a", kDisks / "msdos2111.ima");
  machine.insert("drive_b", written, "written.img");
  const std::string printed = at_dos(machine, "{Ctrl+P}dir b:\n~400fc /b debug.com b:debug.com\n", 1400);
  INFO(printed);
  CHECK(holds(printed, "DEBUG    COM    12146"));
  constexpr std::string_view kCompare = "b:debug.com";
  REQUIRE(holds(printed, kCompare));
  std::string found = printed.substr(printed.find(kCompare) + kCompare.size());
  std::erase_if(found, [](char mark) { return mark == '\r' || mark == '\n'; });
  CHECK(found == "A>"); // it names only differences
}

TEST_CASE("MBC-55x: the first machine starts from its one drive of one side", "[mbc55x][local]") {
  TestMachine machine("mbc55x", "mbc550", {{"memory", std::string("128")}});
  machine.insert_file("drive_a", kDisks / "msdos125b.dsk");
  const std::string printed = at_dos(machine, "{Ctrl+P}dir\n", 600);
  INFO(printed);
  CHECK(holds(printed, "DISKCOPY COM"));
}

TEST_CASE("MBC-55x: BASIC calculates, and its characters of the GRAPH key are there", "[mbc55x][local]") {
  TestMachine machine("mbc55x", "mbc555-2");
  machine.insert_file("drive_a", kDisks / "msdos2111.ima");
  const std::string printed = at_dos(machine, "basic\n~900LPRINT 1300+37;\"a+b=[c]\"\n", 1300);
  INFO(printed);
  CHECK(holds(printed, " 1337 a+b=[c]"));
}

TEST_CASE("MBC-55x: Cash Man plays in colour, by the keyboard and the joystick, with sound", "[mbc55x][local]") {
  const auto play = [](const char* held, const char* player) {
    TestMachine machine("mbc55x", "mbc555-2");
    machine.insert_file("drive_a", kDisks / "cashman.td0");
    machine.run(1500);
    CHECK(colours(machine) == 8);
    print(machine, player, 700);
    bool sounded = false;
    for (int frame = 0; frame < 100; ++frame) {
      auto input = machine.session().make_input();
      if (held != nullptr) {
        input.set_pressed(machine.session().controller().find_button(held).value(), true);
      }
      machine.session().run_frame(input);
      const auto audio = machine.session().core().audio().samples;
      sounded = sounded || std::ranges::any_of(audio, [&](std::int16_t sample) { return sample != audio[0]; });
    }
    CHECK((sounded || held == nullptr));
    return machine.picture();
  };
  const char* const sailor = "{Key PF2}~100{Key PF1}"; // plays by the keyboard, the sheik by the joystick
  const char* const sheik = "{Key PF1}~100";
  const auto walked = play("Keypad 6", sailor); // outside the check, which can't skip
  CHECK(walked != play(nullptr, sailor));
  CHECK(play("P1 Right", sheik) != play(nullptr, sheik));
}

TEST_CASE("MBC-55x: MichTron's protected games start from flux dumps of their disks", "[mbc55x][local]") {
  // They read all of track 1, whose three odd sectors overlap, and look for its CRCs.
  const auto game =
      GENERATE(std::string("0125-Time-Bandit-by-MichTron.hfe"), std::string("0127-Mudpies-by-MichTron.hfe"));
  CAPTURE(game);
  TestMachine machine("mbc55x", "mbc555-2");
  machine.insert_file("drive_a", kDisks / "msdos2111.ima");
  static_cast<void>(at_dos(machine, "", 100));
  machine.insert_file("drive_a", kLocalData / "mbc55x/companje" / game);
  machine.run(100);
  CHECK(colours(machine) == 2); // DOS's green letters
  static_cast<void>(print(machine, game.starts_with("0125") ? "bandit\n" : "mudpies\n", 1500));
  CHECK(colours(machine) > 4);
}

TEST_CASE("MBC-55x: the monochrome socket shows three brightnesses", "[mbc55x][local]") {
  TestMachine machine("mbc55x", "mbc555-2");
  emu::SettingsValues settings(machine.session().factory().settings_schema());
  settings.set("socket", std::string("monochrome"));
  machine.session().core().put_settings(settings);
  machine.insert_file("drive_a", kDisks / "cashman.td0");
  machine.run(1500);
  CHECK(colours(machine) == 3);
}

TEST_CASE("MBC-55x: a run goes on from a savestate as it went", "[mbc55x][local]") {
  TestMachine machine("mbc55x", "mbc555-2");
  machine.insert_file("drive_a", kDisks / "cashman.td0");
  check_replay(machine, 2400, [](int frame) -> std::vector<std::string> {
    if (frame > 1500 && frame < 1506) {
      return {"Key PF2"};
    }
    if (frame > 1600 && frame < 1606) {
      return {"Key PF1"};
    }
    return frame % 60 < 40 ? std::vector<std::string>{"Keypad 6"} : std::vector<std::string>{};
  });
}

TEST_CASE("MBC-55x: a state saved while a disk is written goes on the same", "[mbc55x][local]") {
  TestMachine machine("mbc55x", "mbc555-2");
  machine.insert_file("drive_a", kDisks / "msdos2111.ima");
  machine.insert("drive_b", std::vector<std::uint8_t>(368640), "blank.img");
  at_dos(machine, "format b:\n~700{Key Space}", 800);
  check_replay(machine, 3000, [](int) { return std::vector<std::string>{}; });
}

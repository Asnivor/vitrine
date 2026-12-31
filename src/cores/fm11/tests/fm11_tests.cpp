// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Fujitsu FM-11: Fujitsu's own OS-9 and NitrOS-9 start from both kinds of disk and take commands, and states
// replay.

#include "cores/fm11/display.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

constexpr const char* kModel = "ad2";
constexpr const char* kExModel = "ex";
const std::filesystem::path kDisks = kLocalData / "fm11";

// The text on the screen, whose memory goes round as it scrolls.
std::string text(TestMachine& machine) {
  constexpr std::uint16_t kText = 0x1000;
  std::string shown;
  for (std::uint16_t place = 0; place < kText; place += 2) {
    const std::uint8_t code = machine.peek(place, "Display RAM");
    shown += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
  }
  return shown + shown.substr(0, 160);
}

bool shows(TestMachine& machine, std::string_view wanted) { return text(machine).find(wanted) != std::string::npos; }

void type(TestMachine& machine, std::string_view line) {
  for (const char character : line) {
    const std::string key = character == ' '    ? "SPACE"
                            : character == '\n' ? "RETURN"
                                                : std::string(1, static_cast<char>(std::toupper(character)));
    machine.press({"Key " + key}, 4, 4);
  }
}

} // namespace

TEST_CASE("FM-11: Fujitsu's OS-9 Level II starts from a 2HD disk (local)", "[fm11][local]") {
  TestMachine machine("fm11", kModel);
  machine.insert_file("disk1", kDisks / "roug/x/os92hd00.img");
  const bool started = machine.run_until([&] { return shows(machine, "OS-9"); }, 1500);
  INFO(text(machine));
  CHECK(started);
  machine.run(200);
  CHECK(machine.lit_pixels() > 300);
  cores::testing::check_controls(machine);
}

TEST_CASE("FM-11: NitrOS-9 starts from both kinds of disk (local)", "[fm11][local]") {
  const std::map<std::string, std::string> kFiles = {{"2hd", "fm11-l2-6809-2hd_v0.8.d88"},
                                                     {"2d", "fm11-l1-6809-2d_v0.8.d88"}};
  for (const auto& [disks, file] : kFiles) {
    DYNAMIC_SECTION(file) {
      TestMachine machine("fm11", kModel, {{"disks", disks}});
      machine.insert_file("disk1", kDisks / "releases" / file);
      const bool started = machine.run_until([&] { return shows(machine, "NitrOS-9"); }, 1500);
      INFO(text(machine));
      CHECK(started);
      machine.run(600);
      type(machine, "dir\n");
      machine.run(300);
      INFO(text(machine));
      CHECK(shows(machine, "CMDS"));
    }
  }
}

TEST_CASE("FM-11: F-BASIC V5.0 starts and calculates (local)", "[fm11][local]") {
  TestMachine machine("fm11", kModel);
  machine.insert_file("disk1", kDisks / "nanno/fb2hd00.img");
  CHECK(machine.run_until([&] { return shows(machine, "How many 1MB disk drives"); }, 1000));
  type(machine, "1\n");
  machine.run(120);
  type(machine, "0\n");
  machine.run(120);
  type(machine, "\n");
  CHECK(machine.run_until([&] { return shows(machine, "Bytes Free"); }, 1000));
  machine.run(60);
  type(machine, "print 50-8\n");
  machine.run(60);
  INFO(text(machine));
  CHECK(shows(machine, " 42"));
}

TEST_CASE("FM-11: CP/M-86 and MS-DOS start on the 8088 (local)", "[fm11][local]") {
  struct Disk {
    const char* disks;
    const char* file;
    const char* wanted;
  };
  constexpr Disk kStarts[] = {{"2hd", "fm11_cpm86_2hd_v0.6.d88", "CP/M-86"},
                              {"2d", "fm11_cpm86_2d_v0.6.d88", "CP/M-86"},
                              {"2hd", "fm11_msdos2_2hd_v0.3.d88", "MS-DOS"},
                              {"2d", "fm11_msdos2_2d_v0.3.d88", "MS-DOS"}};
  for (const Disk& disk : kStarts) {
    DYNAMIC_SECTION(disk.file) {
      TestMachine machine("fm11", kExModel, {{"disks", std::string(disk.disks)}});
      machine.insert_file("disk1", kDisks / "releases" / disk.file);
      const bool started = machine.run_until([&] { return shows(machine, disk.wanted); }, 1500);
      INFO(text(machine));
      CHECK(started);
      machine.run(300);
      if (disk.wanted == std::string_view("MS-DOS")) { // which asks for the date and the time
        type(machine, "\n");
        machine.run(60);
        type(machine, "\n");
        machine.run(120);
      }
      type(machine, "dir\n");
      machine.run(300);
      INFO(text(machine));
      CHECK(shows(machine, "ASM86    CMD") != shows(machine, "COM")); // CP/M-86's programs, or MS-DOS's
    }
  }
}

TEST_CASE("FM-11: four drives (local)", "[fm11][local]") {
  TestMachine machine("fm11", kExModel, {{"drives", std::string("4")}});
  machine.insert_file("disk1", kDisks / "releases/fm11_cpm86_2hd_v0.6.d88");
  machine.insert_file("disk4", kDisks / "releases/fm11_cpm86_2hd_v0.6.d88");
  REQUIRE(machine.run_until([&] { return shows(machine, "CP/M-86"); }, 1500));
  machine.run(300);
  auto* disks = machine.session().core().service<emu::DriveActivity>();
  REQUIRE(disks != nullptr);
  CHECK(disks->drives().size() == 4);
  type(machine, "dir h"); // its large drives are E to H
  machine.press({"Key :"});
  type(machine, "\n");
  machine.run(400);
  INFO(text(machine));
  CHECK(shows(machine, "H: "));
  CHECK(shows(machine, "ASM86"));
}

TEST_CASE("FM-11: the 8088's states replay (local)", "[fm11][local]") {
  TestMachine machine("fm11", kExModel);
  machine.insert_file("disk1", kDisks / "releases/fm11_cpm86_2hd_v0.6.d88");
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("FM-11: states replay (local)", "[fm11][local]") {
  TestMachine machine("fm11", kModel);
  machine.insert_file("disk1", kDisks / "roug/x/os92hd00.img");
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("FM-11: a disk of the other kind is refused (local)", "[fm11][local]") {
  TestMachine machine("fm11", kModel, {{"disks", std::string("2d")}});
  CHECK_THROWS(machine.insert("disk1", std::vector<std::uint8_t>(1'021'696), "blank.img"));
}

TEST_CASE("FM-11: the display's planes, and its call to the main processor", "[fm11]") {
  constexpr std::uint16_t kPlaneControl = 0xAFE1;
  constexpr std::uint16_t kCall = 0xAFE7;
  constexpr std::uint16_t kHeard = 0xAFF3;
  const std::vector<std::uint8_t> rom(cores::fm11::Display::kUpperRomSize);
  const std::vector<std::uint8_t> font(cores::fm11::Display::kFontSize);
  cores::fm11::Display display(2'000'000, true);
  display.load_roms(rom, {}, font, {});
  display.power_on();

  display.write(kPlaneControl, 0x07); // all three are written
  display.write(0x0000, 0xA5);
  display.write(kPlaneControl, 0x82); // red is written, blue and green cleared; green read
  display.write(0x0000, 0x3C);
  CHECK(display.read(0x0000) == 0x00);
  CHECK(display.planes[cores::fm11::Display::kPlaneSize] == 0x3C);
  display.write(kPlaneControl, 0x39); // blue is written, the others kept
  display.write(0x0000, 0x11);
  CHECK(display.read(0x0000) == 0x11);
  CHECK(display.planes[cores::fm11::Display::kPlaneSize] == 0x3C);
  CHECK(display.read(0xB000) == 0xFF); // no ROM there

  (void)display.read(kCall);
  CHECK(display.take_events() == cores::fm11::Display::kAttention);
  CHECK(display.read(kHeard) == 0x00); // not acknowledged: it calls again
  CHECK(display.take_events() == cores::fm11::Display::kAttention);
  display.acknowledge();
  CHECK(display.read(kHeard) == 0x80);
  CHECK(display.take_events() == 0);
}
